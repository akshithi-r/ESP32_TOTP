#pragma once

#include "config.h"

void storageBegin();
bool storageReady();

bool calLoad(TouchCal &cal);
void calSave(const TouchCal &cal);

bool userLoad(uint8_t slot, User &user);
bool userSave(uint8_t slot, const char *name, const uint8_t *key, uint8_t keyLen);
bool userDelete(uint8_t slot);
void userList(Print &out);
