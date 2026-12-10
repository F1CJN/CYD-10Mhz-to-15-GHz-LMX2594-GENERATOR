/* ============================================================
   Generateur 15 GHz with LMX2594 avec réference à 100MHz
   Gère les fréquences entre 10MHz et 15 GHz
   Utilisation du module chinois LMX2594 de chez HESUI RF, avec bornier bleu pour le +5V.
   Ce module possède des selfs de charge 7.5 nH type 0805 sur les sorties A et B, a remplacer
   par des résistances de 50 Ohm en taille 805 pour couvrir la gamme de 10MHz à 15 GHz. 
   Attention : certains modules utilisent des selfs de type 0603 beaucoup plus difficiles à remplacer.
   En plus, avec ce type de module, il est facile d'utiliser une fréquence de référence externe via la supression d'un pont de soudure

   Connexions vers module :
     CYD             Module
   SCLK SPI 18 vers  SCK
   MISO SPI 19 non connecté
   MOSI SPI 23 vers  SDI
   SS   SPI 21 vers  CSB
   GND  I2C GND vers  GND
        I2C 25  vers CE

   ESP32 DEV module pour la compilation avec le User_Setup dans le même répertoire que le .ino.
   CYD 4" (ESP32 + ILI9488 320x480) - clavier numérique tactile résistif
   ESP32 DEV module pour la compilation
   Bibliothèque nécessaire : TFT_eSPI 
   Version V1.2 du 10 décembre 2026
   alain.fort.f1cjn at gmail.com
   ============================================================ */

#include <SPI.h>
#include <TFT_eSPI.h>
#include <Preferences.h>

Preferences prefs;
char pending = 0;   // 0 = rien, 'W' = attend un chiffre (écrire), 'M' = attend un chiffre (lire)

TFT_eSPI tft = TFT_eSPI();
SPIClass spiExt(HSPI);     // bus séparé pour le LMX2594 (18/19/23)

//#define DO_CALIBRATION 1
uint16_t calData[5] = { 290, 3599, 192, 3627, 7 };

/* ---------- GÉOMÉTRIE (rotation 1 = paysage 480x320) ---------- */
const int SCR_W = 480;
const int SCR_H = 320;
const int KEY_W = 60;
const int KEY_H = 50;
const int GAP = 6;
const int KEYPAD_X = (SCR_W - (4 * KEY_W + 3 * GAP)) / 2;
const int KEYPAD_Y = 90;

String Freq = "01500000000";
bool typing = false;   // true pendant la saisie


int payload = 0x0000;
int Reg[79];

// Variables de fréquence initiales 
int Giga = 2;
int Mega = 503;
int Kilo = 0;
int Hertz = 0;
boolean LowBand = false;

const int CS = 21;
const int LMX_CE = 25; // GPIO vers CE du LMX

const char* KEY_LABELS[4][4] = {
  { "1", "2", "3", "<" },
  { "4", "5", "6", "C" },
  { "7", "8", "9", "F0" },
  { "W", "0", "M", "F1" }
};

char entry[16] = "";

uint32_t keyColor(int row, int col) {
  return (col == 3 && row != 2) ? TFT_BLACK : TFT_BLACK;
}

void WriteLMX2594(byte adr, int payload) {
  int LoByte = payload & 0xFF;
  int HiByte = (payload & 0xFF00) >> 8;

  spiExt.beginTransaction(SPISettings(1000000, MSBFIRST, SPI_MODE0));
  digitalWrite(CS, LOW);
  spiExt.transfer(adr);     // Envoie le 1er octet
  spiExt.transfer(HiByte);  // Envoie le 2e octet
  spiExt.transfer(LoByte);  // Envoie le 3e octet
  digitalWrite(CS, HIGH);
  spiExt.endTransaction();
  delayMicroseconds(5);
}

void drawKey(int row, int col, uint32_t fill) {
  int x = KEYPAD_X + col * (KEY_W + GAP);
  int y = KEYPAD_Y + row * (KEY_H + GAP);
  tft.fillRect(x, y, KEY_W, KEY_H, fill);  
  tft.drawSmoothRoundRect(x, y, 10, 6, KEY_W, KEY_H, TFT_WHITE, TFT_BLACK);
  tft.setTextColor(TFT_WHITE, fill);  // couleur caracteres clavier
  tft.setTextDatum(MC_DATUM);
  tft.setTextSize(1);
  tft.drawString(KEY_LABELS[row][col], x + KEY_W / 2, y + KEY_H / 2, 4);
}

void drawKeypad() {
  for (int r = 0; r < 4; r++)
    for (int c = 0; c < 4; c++)
      drawKey(r, c, keyColor(r, c));
}

void drawEntry() {
  char txt[20];
  if (typing) {
    // les chiffres tapés remplissent le masque de gauche à droite
    strcpy(txt, "__.___.___.___");
    int len = strlen(entry), k = 0;
    for (int i = 0; txt[i] && k < len; i++)
      if (txt[i] == '_') txt[i] = entry[k++];
  } else {
    // hors saisie : fréquence actuellement programmée
    snprintf(txt, sizeof(txt), "%02d.%03d.%03d.%03d", Giga, Mega, Kilo, Hertz);
  }
  tft.drawRoundRect(52, 25, 350, 45, 6, TFT_WHITE);
  tft.drawRoundRect(51, 24, 352, 47, 6, TFT_WHITE);
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.setTextSize(4);
  tft.setCursor(60, 35);
  tft.print(txt);
  tft.setCursor(410, 35);
  tft.print("Hz");
}


// Fonction pour répartir la saisie en direct dans Giga, Mega, Kilo, Hertz
void updateValuesFromEntry() {
  char sub[5];
  int len = strlen(entry);

  // Valeurs par défaut si le champ est vide
  Giga = 0;
  Mega = 0;
  Kilo = 0;
  Hertz = 0;

  if (len >= 1) {
    int n = (len >= 2) ? 2 : len;
    strncpy(sub, entry, n);
    sub[n] = '\0';
    Giga = atoi(sub);
  }
  if (len >= 3) {
    int n = (len >= 5) ? 3 : (len - 2);
    strncpy(sub, entry + 2, n);
    sub[n] = '\0';
    Mega = atoi(sub);
  }
  if (len >= 6) {
    int n = (len >= 8) ? 3 : (len - 5);
    strncpy(sub, entry + 5, n);
    sub[n] = '\0';
    Kilo = atoi(sub);
  }
  if (len >= 9) {
    int n = (len >= 11) ? 3 : (len - 8);
    strncpy(sub, entry + 8, n);
    sub[n] = '\0';
    Hertz = atoi(sub);
  }
}

void UpdateFREQ() {
  // The recommended sequence for changing frequencies is as:
  // 1. Change the N-divider value.
  // 2. Program the PLL numerator and denominator.
  // 3. Program FCAL_EN (R0[3]) = 1.
  // F_MIN          F_MAX             Multi    OUT_MUX   CHDIV[4:0]
  // 7'500"000'000  15'000"000'000    1        VCO       0 div par 2
  // 3'750"000'000   7'499"999'999    2        CH_DIV    1 div par 4
  // 2'000"000'000   3'749"999'999    4        CH_DIV    2 div par 6
  //

  int VCO[11];
  char buf[13];
  snprintf(buf, sizeof(buf), "%02d%03d%03d%03d", Giga, Mega, Kilo, Hertz);
  Freq = String(buf);
  Serial.print("Freq123=");
  Serial.println(Freq);
  int Multi = 1;
  if ((Giga * 1000 + Mega) < 7500) Multi = 2;
  if ((Giga * 1000 + Mega) < 3750) Multi = 4;
  if ((Giga * 1000 + Mega) < 1875) Multi = 6;
  if ((Giga * 1000 + Mega) < 1250) Multi = 8;
  if ((Giga * 1000 + Mega) < 937) Multi = 12;
  if ((Giga * 1000 + Mega) < 625) Multi = 16;
  if ((Giga * 1000 + Mega) < 468) Multi = 24;
  if ((Giga * 1000 + Mega) < 312) Multi = 32;
  if ((Giga * 1000 + Mega) < 234) Multi = 48;
  if ((Giga * 1000 + Mega) < 156) Multi = 64;
  // if((Giga * 1000 + Mega) < ) Multi = 72 ;  // 72 non utilisé
  if ((Giga * 1000 + Mega) < 117) Multi = 96;
  if ((Giga * 1000 + Mega) < 78) Multi = 128;
  if ((Giga * 1000 + Mega) < 58) Multi = 192;
  if ((Giga * 1000 + Mega) < 39) Multi = 256;
  if ((Giga * 1000 + Mega) < 29) Multi = 384;
  if ((Giga * 1000 + Mega) < 19) Multi = 512;
  if ((Giga * 1000 + Mega) < 14) Multi = 768;
  Serial.print("Multi = ");
  Serial.println(Multi);

  long retenue = 0;
  Serial.print("Calcul VCO= ");
  for (int i = 10; i >= 0; i--) {  // en fonction de multi, on reste dans la plage de fonctionnement des VCOs
    long val = (Freq[i] - '0') * Multi + retenue;
    Serial.print(Freq[i]);
    retenue = val / 10;
    VCO[i] = val % 10;
  }

  unsigned long entier = VCO[0] * 100 + VCO[1] * 10 + VCO[2];  // centaines de MHz pour le VCO
  unsigned long denominateur = 100000000;
  unsigned long numerateur = 0;
  numerateur += VCO[3] * 10000000;
  numerateur += VCO[4] * 1000000;
  numerateur += VCO[5] * 100000;
  numerateur += VCO[6] * 10000;
  numerateur += VCO[7] * 1000;
  numerateur += VCO[8] * 100;
  numerateur += VCO[9] * 10;
  numerateur += VCO[10];
  Serial.print(" num=");
  Serial.print(numerateur);
  Serial.print(" den=");
  Serial.print(denominateur);
  Serial.print(" entier=");
  Serial.println(entier);

  if (Multi == 1)  // 7'500 - 15'000 MHz
  {
    Reg[75] = 0x0800;  // CHANNEL DIVIDER :2
    Reg[45] = 0xC8C0;  // SOURCE = VCO DIRECT
    Reg[31] = 0x03EC;  // DISABLE CHANNEL DIVIDER
  }

  if (Multi == 2)  // 3'750 - 7'499 MHz
  {
    Reg[75] = 0x0800;  // CHANNEL DIVIDER :2
    Reg[45] = 0xC0C0;  // SOURCE = CHANNEL DIVIDER
    Reg[31] = 0x03EC;  // DISABLE CHANNEL DIVIDER
  }

  if (Multi >= 4)  // tous les diviseurs >=4
  {
    Reg[45] = 0xC0C0;  // SOURCE = CHANNEL DIVIDER
    Reg[31] = 0x43EC;
  }  // Enable driver buffer for CHDIV > 2

  if (Multi == 4)        // 2'000 - 3'749 MHz
  { Reg[75] = 0x0840; }  // CHANNEL DIVIDER :4

  if (Multi == 768)      // 10 MHz
  { Reg[75] = 0x0C40; }  // CHANNEL DIVIDER : 768

  if (Multi == 512)      // 20 MHz
  { Reg[75] = 0x0C00; }  // CHANNEL DIVIDER : 512

  if (Multi == 384)      // 28 MHz
  { Reg[75] = 0x0BC0; }  // CHANNEL DIVIDER : 384

  if (Multi == 256)      // 44 MHz
  { Reg[75] = 0x0B80; }  // CHANNEL DIVIDER : 256

  if (Multi == 192)      // 58 MHz
  { Reg[75] = 0x0B40; }  // CHANNEL DIVIDER : 192

  if (Multi == 128)      // 88 MHz
  { Reg[75] = 0x0B00; }  // CHANNEL DIVIDER : 128

  if (Multi == 96)       // 118 MHz
  { Reg[75] = 0x0AC0; }  // CHANNEL DIVIDER : 128

  if (Multi == 72)       // 158 MHz
  { Reg[75] = 0x0A80; }  // CHANNEL DIVIDER : 72

  if (Multi == 64)       // 158 MHz
  { Reg[75] = 0x0A40; }  // CHANNEL DIVIDER : 64

  if (Multi == 48)       // 238 MHz
  { Reg[75] = 0x0A00; }  // CHANNEL DIVIDER : 48

  if (Multi == 32)       // 358 MHz
  { Reg[75] = 0x09C0; }  // CHANNEL DIVIDER : 32

  if (Multi == 24)       // 478 MHz
  { Reg[75] = 0x0980; }  // CHANNEL DIVIDER : 24

  if (Multi == 16)       // 717 MHz
  { Reg[75] = 0x0940; }  // CHANNEL DIVIDER : 16

  if (Multi == 12)       // 957 MHz
  { Reg[75] = 0x0900; }  // CHANNEL DIVIDER : 12

  if (Multi == 8)        // 1436 MHz
  { Reg[75] = 0x08C0; }  // CHANNEL DIVIDER : 8

  if (Multi == 6)        // 2499 MHz
  { Reg[75] = 0x0880; }  // CHANNEL DIVIDER : 6

  // PLL_N - MUST BE >= 28 ... GUARANTEED BY DESIGN
  Reg[36] = entier & 0xFFFF;
  // PLL_DEN
  Reg[38] = (denominateur & 0xFFFF0000) >> 16;
  Reg[39] = denominateur & 0xFFFF;
  // PLL_NUM
  Reg[42] = (numerateur & 0xFFFF0000) >> 16;
  Reg[43] = numerateur & 0xFFFF;

  // UPLOAD THE DATA
  WriteLMX2594(36, Reg[36]);
  Serial.println("ecriture registre R36");
  WriteLMX2594(38, Reg[38]);
  WriteLMX2594(39, Reg[39]);
  WriteLMX2594(42, Reg[42]);
  WriteLMX2594(43, Reg[43]);
  WriteLMX2594(75, Reg[75]);
  WriteLMX2594(45, Reg[45]);
  WriteLMX2594(31, Reg[31]);
  WriteLMX2594(0, (Reg[0] | 0x08));  // FCAL_EN en dernier
  Serial.println("ecriture registre R31");
  delay(5);
}

void InitLMX2594() {
  // R0 – R78 need to be programmed for all scenarios.
  // NOT USED : R107 – R112 Readback
  // NOT USED : R79 – R106 Ramping
  Reg[78] = 0x0003;
  Reg[77] = 0x0000;  // FIXED
  Reg[76] = 0x000C;  // FIXED
  Reg[75] = 0x0880;  // CHDIV
  Reg[74] = 0x0000;
  Reg[73] = 0x003F;
  Reg[72] = 0x0001;
  Reg[71] = 0x0081;
  Reg[70] = 0xC350;
  Reg[69] = 0x0000;
  Reg[68] = 0x03E8;  // FIXED
  Reg[67] = 0x0000;  // FIXED
  Reg[66] = 0x01F4;  // FIXED
  Reg[65] = 0x0000;  // FIXED
  Reg[64] = 0x1388;  // FIXED
  Reg[63] = 0x0000;  // FIXED
  Reg[62] = 0x0322;  // FIXED
  Reg[61] = 0x00A8;  // FIXED
  Reg[60] = 0x0000;
  Reg[59] = 0x0001;
  Reg[58] = 0x8001;
  Reg[57] = 0x0020;  // FIXED
  Reg[56] = 0x0000;  // FIXED
  Reg[55] = 0x0000;  // FIXED
  Reg[54] = 0x0000;  // FIXED
  Reg[53] = 0x0000;  // FIXED
  Reg[52] = 0x0820;  // FIXED
  Reg[51] = 0x0080;  // FIXED
  Reg[50] = 0x0000;  // FIXED
  Reg[49] = 0x4180;  // FIXED
  Reg[48] = 0x0300;  // FIXED
  Reg[47] = 0x0300;  // FIXED
  Reg[46] = 0x07FD;  // FOR LOW CURRENT OUTB_MUX = VCO
  Reg[45] = 0xC0C0;
  Reg[44] = 0x0FA3;  // OUT A ACTIVE, OUT B OFF, MASH = 3
  Reg[43] = 0x0000;
  Reg[42] = 0x0000;
  Reg[41] = 0x0000;
  Reg[40] = 0x0000;
  Reg[39] = 0x03E8;
  Reg[38] = 0x0000;
  Reg[37] = 0x0404;
  Reg[36] = 0x0048;
  Reg[35] = 0x0004;  // FIXED
  Reg[34] = 0x0000;  // PLL_N[18:16]
  Reg[33] = 0x1E21;  // FIXED
  Reg[32] = 0x0393;  // FIXED
  Reg[31] = 0x43EC;
  Reg[30] = 0x318C;  // FIXED
  Reg[29] = 0x318C;  // FIXED
  Reg[28] = 0x0488;  // FIXED
  Reg[27] = 0x0002;  // FIXED
  Reg[26] = 0x0DB0;  // FIXED
  Reg[25] = 0x0C2B;  // FIXED
  Reg[24] = 0x071A;  // FIXED
  Reg[23] = 0x007C;  // FIXED
  Reg[22] = 0x0001;  // FIXED
  Reg[21] = 0x0401;  // FIXED
  Reg[20] = 0xE048;
  Reg[19] = 0x27B7;
  Reg[18] = 0x0064;  // FIXED
  Reg[17] = 0x012C;
  Reg[16] = 0x0080;
  Reg[15] = 0x064F;  // FIXED
  Reg[14] = 0x1E70;
  Reg[13] = 0x4000;  // FIXED
  Reg[12] = 0x5001;
  Reg[11] = 0x0018;
  Reg[10] = 0x10D8;
  Reg[9] = 0x0604;  // DOUBLER = OFF, OSC_2X = 0
  Reg[8] = 0x2000;  //
  Reg[7] = 0x40B2;  //
  Reg[6] = 0xC802;  // FIXED
  Reg[5] = 0x00C8;  // FIXED
  Reg[4] = 0x0A43;  // ACAL_CMP_DLY
  Reg[3] = 0x0642;  // FIXED
  Reg[2] = 0x0500;  // FIXED
  Reg[1] = 0x0808;  // CAL_CLK_DIV
  Reg[0] = 0x251C;  // Fpfd <= 200 MHz

  // Recommended Initial Power-Up Sequence
  // For the most reliable programming, TI recommends this procedure:
  // 1. Apply power to device.
  // 2. Program RESET = 1 to reset registers.
  WriteLMX2594(0x00, (Reg[0] | 0x02));  //0x251E
  // 3. Program RESET = 0 to remove reset.
  WriteLMX2594(0x00, (Reg[0] & ~0x0002));
  // 4. Program registers as shown in the register map in REVERSE order
  for (int i = 78; i >= 0; i--) {
    WriteLMX2594(i, Reg[i]);
  }
  // 5. Wait 100 ms.
  delay(100);
  // 6. Program register R0 one additional time with FCAL_EN = 1 to
  // ensure that the VCO calibration runs from a stable state.
  WriteLMX2594(0x00, (Reg[0] | 0x08));
  delay(100);
  Serial.print(" Fin Init");
}

// Ligne d'état entre la fréquence et le clavier
void showStatus(const char* msg) {
  tft.setTextSize(1);
  tft.setTextDatum(TL_DATUM);
  tft.fillRect(52, 73, 350, 16, TFT_BLACK);
  tft.setTextColor(TFT_YELLOW, TFT_BLACK);
  tft.drawString(msg, 54, 73, 2);
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
}

// Enregistre la fréquence affichée (Giga, Mega, Kilo, Hertz) dans la mémoire n
bool memSave(int n) {
  long mhz = Giga * 1000L + Mega;
  if (mhz < 10 || mhz > 15000) return false;
  char buf[13], key[4];
  snprintf(buf, sizeof(buf), "%02d%03d%03d%03d", Giga, Mega, Kilo, Hertz);
  snprintf(key, sizeof(key), "m%d", n);
  prefs.begin("lmx", false);
  prefs.putString(key, buf);
  prefs.end();
  return true;
}

// Relit la mémoire n dans Giga, Mega, Kilo, Hertz (sans programmer le LMX)
bool memLoad(int n) {
  char key[4];
  snprintf(key, sizeof(key), "m%d", n);
  prefs.begin("lmx", false);
  String v = prefs.getString(key, "");
  prefs.end();
  if (v.length() != 11) return false;   // mémoire vide
  strcpy(entry, v.c_str());
  updateValuesFromEntry();
  entry[0] = '\0';
  return true;
}

// Lit la mémoire n, l'affiche et programme le LMX2594
void recallMem(int n) {
  char msg[32];
  if (!memLoad(n)) {
    snprintf(msg, sizeof(msg), "M%d vide", n);
    showStatus(msg);
    return;
  }
  typing = false;
  drawEntry();
  UpdateFREQ();
  snprintf(msg, sizeof(msg), "M%d lu", n);
  showStatus(msg);
}

void setup() {
  Serial.begin(115000);
  delay(10);
  tft.init();
  tft.setRotation(1);  // landscape 480x320
  tft.fillScreen(TFT_BLACK);
  tft.setTextSize(1);
  tft.setCursor(20, 44);

  char buf[13];
  snprintf(buf, sizeof(buf), "%02d%03d%03d%03d", Giga, Mega, Kilo, Hertz);  // passage
  Freq = String(buf);
  Serial.print("Freq=");
  Serial.println(Freq);  // valeur frequence en String

  Serial.println("Essai 2");
  Serial.println(Freq);
  delay(10);

  spiExt.begin(18, 19, 23, 21);  // SCLK, MISO, MOSI, SS
  pinMode(CS, OUTPUT);
  digitalWrite(CS, HIGH);

#if DO_CALIBRATION
  tft.calibrateTouch(calData, TFT_WHITE, TFT_BLACK, 15);
  Serial.print("uint16_t calData[5] = { ");
  for (int i = 0; i < 5; i++) {
    Serial.print(calData[i]);
    Serial.print(i < 4 ? ", " : " };\n");
  }
  tft.fillScreen(TFT_BLACK);
#endif

  tft.setTouch(calData);
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.setTextDatum(TL_DATUM);
   if (memLoad(0)) Serial.println("M0 chargee");   // sinon : 2,503 GHz par défaut
  drawEntry();
  drawKeypad();

  const int LMX_CE = 25;
  pinMode(LMX_CE, OUTPUT);
  digitalWrite(LMX_CE, LOW);   delay(50);   // coupe le LMX
  digitalWrite(LMX_CE, HIGH);  delay(200);  // Relance proprement le LMX

  InitLMX2594();
  delay(100);
  Serial.println("Fin init");
  UpdateFREQ();
  //Serial.println("Fin Freq");
}

bool mapTouch(int& row, int& col) {
  uint16_t x, y;
  if (!tft.getTouch(&x, &y)) return false;

  int gx = (int)(x - KEYPAD_X) / (KEY_W + GAP);
  int gy = (int)(y - KEYPAD_Y) / (KEY_H + GAP);
  if ((int)x < KEYPAD_X || (int)y < KEYPAD_Y) return false;
  if (gx < 0 || gx > 3 || gy < 0 || gy > 3) return false;

  int ox = KEYPAD_X + gx * (KEY_W + GAP);
  int oy = KEYPAD_Y + gy * (KEY_H + GAP);
  if (x < ox || x >= ox + KEY_W || y < oy || y >= oy + KEY_H) return false;

  row = gy;
  col = gx;
  return true;
}

void handleKey(int row, int col) {
  const char* lbl = KEY_LABELS[row][col];
  drawKey(row, col, TFT_WHITE);
  delay(120);
  drawKey(row, col, keyColor(row, col));

 // Un W ou un M est en attente d'un chiffre
  if (pending) {
    char p = pending;
    pending = 0;
    if (isdigit(lbl[0]) && lbl[1] == '\0') {
      int n = lbl[0] - '0';
      if (p == 'W') {
        char msg[32];
        if (memSave(n)) snprintf(msg, sizeof(msg), "Memorise en M%d", n);
        else snprintf(msg, sizeof(msg), "Hors plage : non memorise");
        showStatus(msg);
      } else {
        recallMem(n);
      }
    } else {
      showStatus("Annule");
    }
    return;
  }
  if (strcmp(lbl, "W") == 0) { pending = 'W'; showStatus("W + chiffre 0-9 : memoriser"); return; }
  if (strcmp(lbl, "M") == 0) { pending = 'M'; showStatus("M + chiffre 0-9 : lire");      return; }
  if (strcmp(lbl, "F1") == 0) { recallMem(1); return; }   // accès rapide à M1
  showStatus("");                                          // efface le message


  if (strcmp(lbl, "C") == 0) {
    entry[0] = '\0';
    typing = true;                       // ajouté : masque vide
  }

else if (strcmp(lbl, "F0") == 0) {
    Serial.printf("");                  // inchangé
    long mhz = Giga * 1000L + Mega;
    if (mhz >= 10 && mhz <= 15000) UpdateFREQ();
    else Serial.println("Frequence hors plage (10 MHz a 15 GHz)");
    typing = false;                      // ajouté
    drawEntry();                         // ajouté : affiche la fréquence validée
    return;
  } 
  else if (strcmp(lbl, "<") == 0) {
    int len = strlen(entry);
    if (len > 0) entry[len - 1] = '\0';
    typing = true;                       // ajouté
  }
   
   else if (isdigit(lbl[0]) && strlen(entry) < 11) {
    strcat(entry, lbl);
    typing = true;                       // ajouté
  }
   else {
    return;
  }
  



  // Met à jour les variables Giga, Mega, Kilo, Hertz immédiatement après chaque touche
  updateValuesFromEntry();

  drawEntry();
}

void loop() {
  static uint32_t lastPress = 0;
  int row, col;

  if (millis() - lastPress > 250 && mapTouch(row, col)) {
    lastPress = millis();
    handleKey(row, col);
    uint16_t tx, ty;
    while (tft.getTouch(&tx, &ty)) delay(10);  // Attendre le relâchement du tactile
  }

  delay(10);
}