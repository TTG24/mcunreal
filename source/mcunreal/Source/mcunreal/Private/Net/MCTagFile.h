// Tag files as worlds and saved hotbars use them: one zipped tag.
#pragma once
#include "Net/MCBuffer.h"

void MCTag_Write(FMCWriter& W, const FNbtTag& Tag);                                          // what is in it, without its kind and name
bool MCTag_Unzip(const TArray<uint8>& Zipped, TArray<uint8>& Plain);
bool MCTag_Load(const TArray<uint8>& Zipped, FNbtTag& Root, bool* bSameAgain = nullptr); // bSameAgain: writing it gives the very same bytes
bool MCTag_Load(const FString& File, FNbtTag& Root);
bool MCTag_Save(const FString& File, const FNbtTag& Root);
struct FMCTagIn // puts things into a compound
{
	FNbtTag& To; explicit FMCTagIn(FNbtTag& In) : To(In) { To.Type = ENbtType::Compound; }
	FNbtTag& New(const TCHAR* Key, ENbtType Type) { TUniquePtr<FNbtTag>& T = To.Compound.Add(Key, MakeUnique<FNbtTag>()); T->Type = Type; return *T; }
	void Text(const TCHAR* Key, const FString& V) { New(Key, ENbtType::String).Str = V; } void Whole(const TCHAR* Key, int32 V) { New(Key, ENbtType::Int).I = V; } void Bytes(const TCHAR* Key, const TArray<uint8>& V) { New(Key, ENbtType::ByteArray).ByteArray = V; }
};
