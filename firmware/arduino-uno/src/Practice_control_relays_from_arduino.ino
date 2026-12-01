/**
 * @file Practice_control_relays_from_arduino.ino
 * @brief Historical input-mirroring Uno sketch retained for comparison.
 *
 * Behavior is unchanged from the imported sketch; explanatory comments were added.
 * D4->D8, D5->D9, D6->D10, D7->D11 copy electrical levels every loop, then wait
 * three seconds. There is no per-outlet mapping, timeout or explicit OFF startup.
 * Use relay_test.cpp to understand the newer manual outlet controller.
 */
// Historical startup configures directions but does not preload an inactive relay level.
void setup() {
  pinMode(4,INPUT);
  pinMode(5,INPUT);
  pinMode(6,INPUT);
  pinMode(7,INPUT);
  pinMode(8,OUTPUT);
  pinMode(9,OUTPUT);
  pinMode(10,OUTPUT);
  pinMode(11,OUTPUT);
  Serial.begin(9600);
}

// Copy raw inputs, not semantic ON/OFF states. Contact wiring determines load behavior.
void loop() {
  if(digitalRead(4) == HIGH){
    digitalWrite(8,HIGH);
    Serial.println("high");
  }
  else{digitalWrite(8,LOW);
  Serial.println("low");
  }
if(digitalRead(5) == HIGH){
    digitalWrite(9,HIGH);
    Serial.println("high");
  }
  else{digitalWrite(9,LOW);
  Serial.println("low");
  }
  if(digitalRead(6) == HIGH){
    digitalWrite(10,HIGH);
    Serial.println("high");
  }
  else{digitalWrite(10,LOW);
  Serial.println("low");
  }
  if(digitalRead(7) == HIGH){
    digitalWrite(11,HIGH);
    Serial.println("high");
  }
  else{digitalWrite(11,LOW);
  Serial.println("low");
  }
  
  delay(3000);
}
