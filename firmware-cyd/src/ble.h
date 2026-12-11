// Wireless link: the serial protocol over BLE. Included by main.cpp after prefs.
//
// Two locks:
//   1. BLE pairing with a six-digit code, encrypted and authenticated access only. A code is only
//      ever shown while "Pair a computer" is open on the screen.
//   2. A secret key, set once over USB (host/ble_setup.py). The board proves it has it (AUTH), and
//      signs every permission answer, so that a look-alike device cannot approve anything.
#pragma once
#include <NimBLEDevice.h>
#include <freertos/stream_buffer.h>
#include <mbedtls/md.h>

#define BLE_NAME "Plant-a-seed"
#define BLE_SERVICE "6e400001-b5a3-f393-e0a9-e50e24dcca9e"
#define BLE_RX "6e400002-b5a3-f393-e0a9-e50e24dcca9e"
#define BLE_TX "6e400003-b5a3-f393-e0a9-e50e24dcca9e"

static const uint32_t PAIRING_TIME = 120000;
static NimBLECharacteristic *bleTx;
static StreamBufferHandle_t bleIn;
static volatile bool bleSecure = false, bleDropped = false, bleChanged = true;
static volatile uint32_t pairingUntil = 0, passkey = 0;  // passkey is non-zero while it must be shown
static volatile uint16_t bleConn = 0;
static uint8_t bleKey[32];
static bool bleHasKey = false;

static bool pairingOpen() { return pairingUntil && (int32_t)(pairingUntil - millis()) > 0; }

class BleServer : public NimBLEServerCallbacks {
  void onConnect(NimBLEServer *, ble_gap_conn_desc *d) override {
    bleConn = d->conn_handle;
    bleChanged = true;
  }
  void onDisconnect(NimBLEServer *) override {
    bleSecure = false;
    bleDropped = bleChanged = true;
    passkey = 0;
    NimBLEDevice::startAdvertising();
  }
  uint32_t onPassKeyRequest() override {
    uint32_t key = 100000 + esp_random() % 900000;
    if (pairingOpen()) passkey = key;  // otherwise nobody ever learns it
    bleChanged = true;
    return key;
  }
  void onAuthenticationComplete(ble_gap_conn_desc *d) override {
    bleSecure = d->sec_state.encrypted && d->sec_state.authenticated;
    passkey = 0;
    bleChanged = true;
    if (bleSecure) {
      pairingUntil = 0;
    } else {
      NimBLEDevice::deleteBond(NimBLEAddress(d->peer_id_addr));
      NimBLEDevice::getServer()->disconnect(d->conn_handle);
    }
  }
};

class BleRx : public NimBLECharacteristicCallbacks {
  // Runs on the Bluetooth task: only queue the bytes, the main loop reads them.
  void onWrite(NimBLECharacteristic *c) override {
    std::string v = c->getValue();
    if (bleSecure && xStreamBufferSpacesAvailable(bleIn) >= v.size()) xStreamBufferSend(bleIn, v.data(), v.size(), 0);
  }
};

static void bleBegin() {
  bleIn = xStreamBufferCreate(4096, 1);
  bleHasKey = prefs.getBytesLength("blekey") == sizeof(bleKey) && prefs.getBytes("blekey", bleKey, sizeof(bleKey));
  NimBLEDevice::init(BLE_NAME);
  NimBLEDevice::setSecurityAuth(true, true, true);
  NimBLEDevice::setSecurityIOCap(BLE_HS_IO_DISPLAY_ONLY);
  NimBLEServer *server = NimBLEDevice::createServer();
  server->setCallbacks(new BleServer());
  NimBLEService *service = server->createService(BLE_SERVICE);
  NimBLECharacteristic *rx = service->createCharacteristic(
      BLE_RX, NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_ENC | NIMBLE_PROPERTY::WRITE_AUTHEN);
  rx->setCallbacks(new BleRx());
  bleTx = service->createCharacteristic(BLE_TX, NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::READ_ENC |
                                                    NIMBLE_PROPERTY::READ_AUTHEN | NIMBLE_PROPERTY::NOTIFY);
  service->start();
  NimBLEAdvertising *adv = NimBLEDevice::getAdvertising();
  adv->addServiceUUID(BLE_SERVICE);
  adv->setScanResponse(true);
  adv->start();
}

// Send one line to the computer, in pieces small enough for any connection.
static void bleSend(const String &line) {
  if (!bleSecure) return;
  String out = line + "\n";
  for (size_t i = 0; i < out.length(); i += 20) {
    bleTx->setValue((const uint8_t *)out.c_str() + i, min<size_t>(20, out.length() - i));
    bleTx->notify();
    delay(8);
  }
}

static String sign(const String &message) {  // first 16 bytes of HMAC-SHA256, as hex
  uint8_t mac[32];
  mbedtls_md_hmac(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), bleKey, sizeof(bleKey),
                  (const uint8_t *)message.c_str(), message.length(), mac);
  char hex[33];
  for (int i = 0; i < 16; i++) sprintf(hex + 2 * i, "%02x", mac[i]);
  return hex;
}

static bool bleSetKey(const String &hex) {
  if (hex.length() != 64) return false;
  for (int i = 0; i < 32; i++) {
    unsigned v;
    if (sscanf(hex.substring(2 * i, 2 * i + 2).c_str(), "%2x", &v) != 1) return false;
    bleKey[i] = v;
  }
  prefs.putBytes("blekey", bleKey, sizeof(bleKey));
  return bleHasKey = true;
}

static void bleForget() {
  NimBLEDevice::deleteAllBonds();
  prefs.remove("blekey");
  bleHasKey = false;
  pairingUntil = 0;
  if (bleSecure) NimBLEDevice::getServer()->disconnect(bleConn);
  bleChanged = true;
}
