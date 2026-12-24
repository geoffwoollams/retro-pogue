// The settings --set takes.
#pragma once

#include "common.h"

namespace pogue {

// Takes NAME=VALUE; returns what is wrong with it, or nothing
std::string Set(const std::string& text);
const std::string& Get(const char* name);
bool On(const char* name);
int PrintSettings();

} // namespace pogue
