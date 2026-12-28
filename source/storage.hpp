#pragma once
#include <stdio.h>

#define FEZ_SAVE_DIRECTORY "sdmc:/3ds/fez"
#ifndef FEZ_DATA_DIRECTORY
#define FEZ_DATA_DIRECTORY FEZ_SAVE_DIRECTORY "/data"
#endif

namespace fez::storage {
enum class Status { Ready, Missing, Incompatible, Incomplete, LoadError };
struct Result {
    Status status;
    char name[48];
};
using Progress = void(*)(unsigned done,unsigned total);
Result inspect(const char* root,Progress progress=nullptr);
bool bundled();
bool multilingual();
unsigned scanned();
void instructions(const Result& result);
void beginLoading(bool visible);
void loading(unsigned percent);
void checked(unsigned done,unsigned total);
#ifdef FEZ_DIAGNOSTICS
void timing(FILE* output);
#endif
} // namespace fez::storage
