// Compiles Manglish to JavaScript for the browser. See web.cpp.
#pragma once
#include "interp.h"

struct WebProgram {
    std::string script;
    std::vector<std::string> files;           // every source file that went into it
    std::vector<std::string> warnings;
};
WebProgram compileWeb(const std::string& path);                 // throws ScriptError
std::string webPage(const std::string& path, const std::string& script);   // one complete HTML file
const std::vector<const char*>& webRuntime();
extern const char* const HTML_TAGS;           // every html.<tag>(), separated by spaces
