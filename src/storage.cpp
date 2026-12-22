#include "storage.h"

#include <EEPROM.h>
#include <string.h>

static const int EEPROM_BYTES = 512;
static const char MAGIC[4] = {'T', 'O', 'T', '1'};

struct Store {
  char magic[4];
  TouchCal cal;
  User users[MAX_USERS];
};

static_assert(sizeof(Store) <= EEPROM_BYTES, "user store does not fit in EEPROM");

static Store store;
static bool ready = false;

static void blankStore() {
  memset(&store, 0, sizeof(store));
  memcpy(store.magic, MAGIC, 4);
}

static void persist() {
  EEPROM.put(0, store);
  EEPROM.commit();
}

void storageBegin() {
  EEPROM.begin(EEPROM_BYTES);
  EEPROM.get(0, store);
  if (memcmp(store.magic, MAGIC, 4) != 0 || sizeof(store) > EEPROM_BYTES) {
    blankStore();
    persist();
  }
  ready = true;
}

bool storageReady() {
  return ready;
}

bool calLoad(TouchCal &cal) {
  if (store.cal.valid != 0xC5) {
    return false;
  }
  cal = store.cal;
  return true;
}

void calSave(const TouchCal &cal) {
  store.cal = cal;
  store.cal.valid = 0xC5;
  persist();
}

bool userLoad(uint8_t slot, User &user) {
  if (slot < 1 || slot > MAX_USERS) {
    return false;
  }
  const User &saved = store.users[slot - 1];
  if (saved.used != 1 || saved.keyLen == 0 || saved.keyLen > KEY_MAX) {
    return false;
  }
  user = saved;
  user.name[NAME_LEN - 1] = '\0';
  return true;
}

bool userSave(uint8_t slot, const char *name, const uint8_t *key, uint8_t keyLen) {
  if (slot < 1 || slot > MAX_USERS || name == nullptr || name[0] == '\0' || keyLen == 0 || keyLen > KEY_MAX) {
    return false;
  }
  User &dest = store.users[slot - 1];
  memset(&dest, 0, sizeof(dest));
  dest.used = 1;
  strncpy(dest.name, name, NAME_LEN - 1);
  dest.keyLen = keyLen;
  memcpy(dest.key, key, keyLen);
  persist();
  return true;
}

bool userDelete(uint8_t slot) {
  if (slot < 1 || slot > MAX_USERS) {
    return false;
  }
  memset(&store.users[slot - 1], 0, sizeof(User));
  persist();
  return true;
}

void userList(Print &out) {
  for (uint8_t slot = 1; slot <= MAX_USERS; ++slot) {
    User user;
    if (userLoad(slot, user)) {
      out.printf("%u %s\n", slot, user.name);
    } else {
      out.printf("%u -\n", slot);
    }
  }
}
