#include "toast_font.hpp"
#include <windows.h>
#include <dwrite.h>
#include <cassert>
#include <filesystem>
int main(int argc,char** argv){assert(argc==2);achievements::runtime::ToastFont font(std::filesystem::u8path(argv[1]));assert(font.factory()&&font.collection());UINT32 index=0;BOOL exists=FALSE;assert(SUCCEEDED(font.collection()->FindFamilyName(L"Audiowide",&index,&exists))&&exists);}
