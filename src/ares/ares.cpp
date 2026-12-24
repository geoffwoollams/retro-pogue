// In place of ares.cpp.in, which is for a window of its own
#include <ares/ares.hpp>
#include <ares/debug/debug.cpp>
#include <nall/gdb/server.cpp>
#include <ares/node/node.cpp>

namespace ares {

Platform* platform = nullptr;
atomic<bool> _runAhead = false;

const string Name = "ares";
const string Version = "148";
const string Copyright = "";
const string License = "ISC";
const string LicenseURI = "";
const string Website = "";
const string WebsiteURI = "";
const u32 SerializerSignature = 0x31545342;

}
