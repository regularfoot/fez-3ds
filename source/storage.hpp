#pragma once

#define FEZ_SAVE_DIRECTORY "sdmc:/3ds/fez"
#define FEZ_DATA_DIRECTORY FEZ_SAVE_DIRECTORY "/data"

namespace fez::storage {
enum class Status { Ready, Missing, Incompatible, Incomplete, LoadError };
struct Result {
    Status status;
    char name[48];
};
Result inspect(const char* root);
void instructions(const Result& result);
} // namespace fez::storage
