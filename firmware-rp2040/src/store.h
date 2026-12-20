// What the ESP32 boards keep in "Preferences", here one small file per key in the flash file system.
#pragma once
#include <LittleFS.h>

class Preferences {
  String path(const char *key) { return String("/p_") + key; }
  size_t write(const char *key, const void *data, size_t n) {
    File f = LittleFS.open(path(key), "w");
    if (!f) return 0;
    size_t done = f.write((const uint8_t *)data, n);
    f.close();
    return done;
  }
  template <class T> T read(const char *key, T fallback) {
    T value;
    return getBytesLength(key) == sizeof(T) && getBytes(key, &value, sizeof(T)) == sizeof(T) ? value : fallback;
  }

 public:
  void begin(const char *) { LittleFS.begin(); }  // formats the area the first time
  size_t getBytesLength(const char *key) {
    if (!LittleFS.exists(path(key))) return 0;
    File f = LittleFS.open(path(key), "r");
    size_t n = f ? f.size() : 0;
    if (f) f.close();
    return n;
  }
  size_t getBytes(const char *key, void *to, size_t n) {
    if (!LittleFS.exists(path(key))) return 0;
    File f = LittleFS.open(path(key), "r");
    if (!f) return 0;
    size_t done = f.read((uint8_t *)to, n);
    f.close();
    return done;
  }
  size_t putBytes(const char *key, const void *data, size_t n) { return write(key, data, n); }
  String getString(const char *key, const char *fallback) {
    if (!LittleFS.exists(path(key))) return fallback;
    File f = LittleFS.open(path(key), "r");
    String s = f ? f.readString() : String(fallback);
    if (f) f.close();
    return s;
  }
  void putString(const char *key, const String &s) { write(key, s.c_str(), s.length()); }
  void remove(const char *key) { LittleFS.remove(path(key)); }
  uint8_t getUChar(const char *key, uint8_t d) { return read<uint8_t>(key, d); }
  int8_t getChar(const char *key, int8_t d) { return read<int8_t>(key, d); }
  uint32_t getUInt(const char *key, uint32_t d) { return read<uint32_t>(key, d); }
  bool getBool(const char *key, bool d) { return read<uint8_t>(key, d); }
  void putUChar(const char *key, uint8_t v) { write(key, &v, 1); }
  void putChar(const char *key, int8_t v) { write(key, &v, 1); }
  void putUInt(const char *key, uint32_t v) { write(key, &v, 4); }
  void putBool(const char *key, bool v) { putUChar(key, v); }
};

// No card slot: garden.h's second copy goes nowhere.
#define FILE_WRITE "w"
static struct NoCard {
  File open(const char *, const char * = "r") { return File(); }
} CARD;
