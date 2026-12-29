#pragma once

#include "CoreMinimal.h"
#include "Net/MCCommandTree.h"

// MCCommandParse — Q285 step 2: client-side reader for a typed command against GMCCommandTree,
// mirroring brigadier CommandDispatcher.parse. brigadier sources are NOT in mc264src; the parse
// algorithm and StringReader rules are ported from com.mojang.brigadier (CommandDispatcher.parse,
// StringReader, CommandSyntaxException) with exception keys from m264/net/minecraft/commands/
// BrigadierExceptions.java:9-78. Client-side wiring mirrors c264/net/minecraft/client/gui/
// components/CommandSuggestions.java:279-360 (getExceptionMessage / updateUsageInfo / fillNodeUsage).

// CommandSyntaxException port: translated message + cursor + literalIncorrect flag.
struct FMCFail
{
	FString Msg;          // e.getRawMessage() translated (CommandSuggestions.java:280)
	int32 Cursor = 0;     // e.getCursor() (CommandSuggestions.java:284)
	bool bLiteral = false; // literalIncorrect type; counted by CommandSuggestions.java:295-296
};

// StringReader port (com.mojang.brigadier.StringReader). peek() at EOF returns ' ' (brigadier).
struct FMCParseReader
{
	const FString* Input;
	int32 Cursor = 0;
	FMCFail Pending; // set by the throwing reads below
	bool bFailed = false;

	explicit FMCParseReader(const FString& In) : Input(&In) {}

	bool CanRead(int32 Ahead = 0) const { return Cursor + Ahead < Input->Len(); }
	TCHAR Peek(int32 Ahead = 0) const { return CanRead(Ahead) ? (*Input)[Cursor + Ahead] : TEXT(' '); }
	TCHAR Read() { return (*Input)[Cursor++]; }
	void Skip(int32 Count = 1) { Cursor += Count; }
	void SetCursor(int32 Pos) { Cursor = Pos; }
	int32 GetCursor() const { return Cursor; }
	int32 GetTotalLength() const { return Input->Len(); }
	FString GetRemaining() const { return Input->Mid(Cursor); } // StringReader.getRemaining
	bool Failed() const { return bFailed; }
	FMCFail TakeFail() { bFailed = false; FMCFail F = Pending; return F; }
	void Fail(const FString& Msg) { bFailed = true; Pending.Msg = Msg; Pending.Cursor = Cursor; Pending.bLiteral = false; }

	void SkipWhitespace();               // while canRead && peek == ' '
	static bool IsUnquotedChar(TCHAR C); // 0-9 A-Z a-z _ - . +
	FString ReadUnquotedString();        // while canRead && IsUnquotedChar(peek)
	FString ReadUntilSpace();            // while canRead && peek != ' ' (the types that scan themselves)
	FString ReadString();                // '"' or '\'' -> quoted, else unquoted (StringReader.readString)
	bool ReadQuotedString(FString& Out); // false = unterminated -> READER_EXPECTED_END_OF_QUOTE
	int32 ReadInt();                     // optional '-' + digits; no digits -> READER_EXPECTED_INT, cursor reset
	int64 ReadLong();
	double ReadDouble();                 // scan [0-9+-.eE] then parse; failure -> READER_INVALID_DOUBLE(scanned)
	float ReadFloat();
	bool ReadBool();                     // word must be true/false -> READER_INVALID_BOOL(word) / READER_EXPECTED_BOOL
};

// One consumed element (brigadier ParsedArgument; start/end read by CommandSuggestions.java:391-396).
struct FMCParseNode
{
	int32 Start = 0;
	int32 End = 0;
	uint8 Kind = 1; // 1 literal, 2 argument (FMCCommandNode.Type, MCCommandTree.h:26)
	FString Text;   // consumed substring
	int32 NodeIndex = -1;
	int32 ArgTypeId = -1; // -1 for literal/root; else COMMAND_ARGUMENT_TYPE id (MCCommandTree.h:28)
};

// GMC_ParseCommand result.
struct FMCParseResult
{
	TArray<FMCParseNode> Nodes;
	int32 StopPos = 0;    // reader cursor where reading stopped (CommandDispatcher.parse)
	int32 StopNode = -1;  // node at the stop; smart-usage parent (CommandSuggestions.java:311-314, :350)
	bool bHasError = false;
	FString Error;        // translated message with context (getExceptionMessage CommandSuggestions.java:279-285)
	int32 ErrorPos = -1;  // e.getCursor()
	TArray<FString> Usage; // getSmartUsage lines at StopNode, literals filtered (fillNodeUsage CommandSuggestions.java:343-360)
};

// Parses Cmd against Tree like brigadier CommandDispatcher.parse: literal children first (prefix
// match, no word boundary), redirects followed, required children contested by furthest cursor
// (parseArgument retry loop), terminal trailing check -> dispatcherUnknownCommand. Fills Nodes,
// StopPos/StopNode, Error (with "command.context.parse_error" context) and Usage.
void GMC_ParseCommand(const FMCCommandTree& Tree, const FString& Cmd, FMCParseResult& Out, bool bSlash = false); // bSlash: Cmd came after a "/" that counts in the positions shown
bool GMC_ArgReads(int32 ArgTypeId, const FString& Text); // Commands.createValidator
FString GMC_ExceptionText(const FString& Msg, const FString& Input, int32 Cursor);

// getSmartUsage(node) (CommandDispatcher.fillSmartUsage, depth cap i > 5): usage lines for node
// and its required children; "<name|sugg1|sugg2>" when SuggestLiterals exist (MCCommandTree.h:42).
void GMC_GetSmartUsage(const FMCCommandTree& Tree, int32 NodeIndex, TArray<FString>& OutLines);