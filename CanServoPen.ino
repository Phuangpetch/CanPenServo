#include <Servo.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <string.h>   // for strlen

#define Prox 4   // Metal sensor (LOW = metal detected)
#define IR1  5   // Object detect sensor 1 (LOW = object present)
#define IR2  6   // Object detect sensor 2 (LOW = object present)

Servo servoCan;
Servo servoPen;

LiquidCrystal_I2C lcd(0x27, 16, 2);

// ---- Servo angle configuration (PEN) ----
const int PEN_HOLD_ANGLE = 0;    // holding position (no drop)
const int PEN_DROP_ANGLE = 150;   // drop position (adjust if needed)

// ---- Servo angle configuration (CAN) ----
const int CAN_CLOSED_ANGLE = 0;
const int CAN_DROP_ANGLE   = 150;

int  count = 0;    // Number of valid metal cans
bool state = 0;    // 0 = ready to process this object, 1 = already processed

// ---------- millis timing ----------
unsigned long lastCheckTime = 0;
const unsigned long CHECK_INTERVAL = 1000;  // check every 1 second

bool waitingForMetalCheck = false;
unsigned long metalCheckStart = 0;
const unsigned long METAL_DELAY = 2000;     // wait 2 seconds after IR detected

// ---------- LCD helper: center printing (max 16 chars) ----------

// Print constant C-string centered on given row (0 or 1)
void lcdPrintCenter(uint8_t row, const char *msg) {
  int len = strlen(msg);
  if (len > 16) len = 16;           // safety: do not exceed 16 chars

  int col = 0;
  if (len < 16) {
    col = (16 - len) / 2;
  }

  lcd.setCursor(col, row);
  for (int i = 0; i < len; i++) {
    lcd.print(msg[i]);
  }

  // Clear trailing chars to the end of line if any
  int endPos = col + len;
  if (endPos < 16) {
    for (int i = endPos; i < 16; i++) {
      lcd.print(' ');
    }
  }
}

// Print dynamic buffer (already prepared, <=16 chars) centered
void lcdPrintCenterDyn(uint8_t row, char *buf) {
  int len = strlen(buf);
  if (len > 16) len = 16;

  int col = 0;
  if (len < 16) {
    col = (16 - len) / 2;
  }

  lcd.setCursor(col, row);
  for (int i = 0; i < len; i++) {
    lcd.print(buf[i]);
  }

  // Clear trailing chars
  int endPos = col + len;
  if (endPos < 16) {
    for (int i = endPos; i < 16; i++) {
      lcd.print(' ');
    }
  }
}

// Helper: show main screen with current count
void showMainScreen() {
  Serial.println(F("[showMainScreen] Update LCD main screen"));
  lcd.clear();

  lcdPrintCenter(0, "3 Can to 1 Pen");

  char line2[17];   // max 16 chars + null
  snprintf(line2, sizeof(line2), "%d of 3", count); // "X of 3"
  lcdPrintCenterDyn(1, line2);
}

// Helper: show waiting status while checking metal
void showWaitingScreen(byte remainSec) {
  lcd.clear();
  lcdPrintCenter(0, "3 Can to 1 Pen");

  char line2[17];
  // "Wait Xs metal" -> within 16 chars
  snprintf(line2, sizeof(line2), "Wait %ds metal", remainSec);
  lcdPrintCenterDyn(1, line2);
}

void penOut() {
  Serial.println(F("[penOut][ACTION] Start pen dispenser"));

  lcd.clear();
  lcdPrintCenter(0, "Reward ready!");
  lcdPrintCenter(1, "Dispense pen");

  // Move from hold angle to drop angle
  Serial.print(F("[penOut] ServoPen -> "));
  Serial.println(PEN_DROP_ANGLE);
  servoPen.write(PEN_DROP_ANGLE);
  delay(700);  // hold long enough to let pen fall

  Serial.print(F("[penOut] ServoPen -> "));
  Serial.println(PEN_HOLD_ANGLE);
  servoPen.write(PEN_HOLD_ANGLE);
  delay(500);

  Serial.println(F("[penOut] Done"));
}

void canOut() {
  Serial.println(F("[canOut][ACTION] Open can gate"));

  // Start from closed, rotate to drop, then back
  Serial.print(F("[canOut] ServoCan -> "));
  Serial.println(CAN_DROP_ANGLE);
  servoCan.write(CAN_DROP_ANGLE);
  delay(500);

  Serial.print(F("[canOut] ServoCan -> "));
  Serial.println(CAN_CLOSED_ANGLE);
  servoCan.write(CAN_CLOSED_ANGLE);
  delay(500);

  Serial.println(F("[canOut] Done"));
}

void setup() {
  Serial.begin(9600);
  Serial.println();
  Serial.println(F("=== System Boot ==="));

  pinMode(Prox, INPUT);
  pinMode(IR1, INPUT);
  pinMode(IR2, INPUT);
  // If needed:
  // pinMode(Prox, INPUT_PULLUP);
  // pinMode(IR1, INPUT_PULLUP);
  // pinMode(IR2, INPUT_PULLUP);

  lcd.begin();      // user preference: begin() with no parameters
  lcd.backlight();

  servoPen.attach(10); // 0-180
  servoCan.attach(11); // 0-180

  servoPen.write(PEN_HOLD_ANGLE);
  servoCan.write(CAN_CLOSED_ANGLE);
  Serial.print(F("[setup] ServoPen -> "));
  Serial.println(PEN_HOLD_ANGLE);
  Serial.print(F("[setup] ServoCan -> "));
  Serial.println(CAN_CLOSED_ANGLE);
  delay(500);

  // ---- Test: drop pen once in setup ----
  Serial.println(F("[setup] Pen test drop START"));
  servoPen.write(PEN_DROP_ANGLE);
  Serial.print(F("[setup] ServoPen -> "));
  Serial.println(PEN_DROP_ANGLE);
  delay(700);
  servoPen.write(PEN_HOLD_ANGLE);
  Serial.print(F("[setup] ServoPen -> "));
  Serial.println(PEN_HOLD_ANGLE);
  delay(500);
  Serial.println(F("[setup] Pen test drop DONE"));
  // ---- End pen test ----

  count = 0;
  state = 0;
  waitingForMetalCheck = false;

  showMainScreen();

  lastCheckTime = millis();

  Serial.println(F("[setup] Init done"));
}

void loop() {
  unsigned long now = millis();

  // Run the main check every 1 second
  if (now - lastCheckTime >= CHECK_INTERVAL) {
    lastCheckTime = now;

    int ir1 = digitalRead(IR1);
    int ir2 = digitalRead(IR2);
    int prox = digitalRead(Prox);

    Serial.print(F("[loop][CHECK] IR1="));
    Serial.print(ir1);
    Serial.print(F(" IR2="));
    Serial.print(ir2);
    Serial.print(F(" Prox="));
    Serial.print(prox);
    Serial.print(F(" state="));
    Serial.print(state);
    Serial.print(F(" count="));
    Serial.println(count);

    if (!waitingForMetalCheck) {
      // Step 1: detect object by IR sensors
      if (ir1 == LOW || ir2 == LOW) {
        Serial.println(F("[loop][CHECK ACTIVE] Object detected -> start 2s timer"));

        // LCD: show checking metal
        lcd.clear();
        lcdPrintCenter(0, "3 Can to 1 Pen");
        lcdPrintCenter(1, "Checking metal");

        waitingForMetalCheck = true;
        metalCheckStart = now;  // record start time
      }
      else if (ir1 == HIGH && ir2 == HIGH) {
        // IR path clear, no object present
        if (state != 0) {
          Serial.println(F("[loop] IR clear and not waiting, reset state to 0"));
        }
        state = 0;
      }
    }
    else {
      // waitingForMetalCheck == true
      unsigned long elapsed = now - metalCheckStart;

      if (elapsed >= METAL_DELAY) {
        Serial.println(F("[loop][CHECK ACTIVE] 2s passed -> metal check now"));

        // Read sensors again for final decision
        ir1 = digitalRead(IR1);
        ir2 = digitalRead(IR2);
        prox = digitalRead(Prox);

        Serial.print(F("[loop][METAL CHECK] IR1="));
        Serial.print(ir1);
        Serial.print(F(" IR2="));
        Serial.print(ir2);
        Serial.print(F(" Prox="));
        Serial.println(prox);

        // Step 2: check metal sensor
        if (prox == LOW && state == 0) {
          Serial.println(F("[loop][ACTION] Metal detected and state=0 -> count++"));
          count++;
          state = 1;

          // LCD: show metal OK and count
          lcd.clear();
          lcdPrintCenter(0, "3 Can to 1 Pen");
          char line2[17];
          snprintf(line2, sizeof(line2), "Metal OK %d of 3", count);
          lcdPrintCenterDyn(1, line2);

          Serial.print(F("[loop] New count = "));
          Serial.println(count);

          canOut();  // drop metal object
        }
        else if (prox == HIGH) {
          Serial.println(F("[loop][ACTION] No metal found (Prox HIGH)"));

          // LCD: show non-metal warning
          lcd.clear();
          lcdPrintCenter(0, "No metal found");
          lcdPrintCenter(1, "Try again");

          canOut();  // let non-metal object fall

          Serial.println(F("[loop] Non-metal dropped, keeping same count"));
          delay(2000);  // keep message on screen
          showMainScreen();
        }

        // End of one metal-check cycle
        waitingForMetalCheck = false;
      }
      else {
        // Still waiting for metal delay to finish
        byte remainSec = (byte)((METAL_DELAY - elapsed) / 1000);
        Serial.print(F("[loop] Waiting for metal check... "));
        Serial.print(remainSec);
        Serial.println(F(" s remaining"));

        // LCD: show countdown (centered)
        showWaitingScreen(remainSec);
      }
    }

    // Step 3: check if 3 cans collected -> give 1 pen
    if (count == 3) {
      Serial.println(F("[loop][ACTION] count == 3 -> penOut()"));

      penOut();

      count = 0;
      Serial.println(F("[loop] count reset to 0 after penOut()"));
      showMainScreen();
    }
  }

  // Additional non-timed logic can be added here if needed
}
