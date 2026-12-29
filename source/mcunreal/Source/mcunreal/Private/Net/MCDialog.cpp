#include "Net/MCDialog.h"
#include "Gui/MCHud.h"
#include "Gui/MCTooltip.h"
#include "Net/MCTagFile.h"
#include "Net/MCTagStore.h"
#include "World/MCItemModels.h"

namespace
{
using FRegs = FMCDialogData::FRegistries; constexpr int32 Widest = 1024; FString Bare(const FString& S) { FString R = S; R.RemoveFromStart(TEXT("minecraft:")); return R; }
struct FIn // looks things up in a tag
{
	const FNbtTag& T; const FNbtTag* At(const TCHAR* Key) const { return T.Type == ENbtType::Compound ? T.Find(Key) : nullptr; } FString Text(const TCHAR* Key, const FString& Else = FString()) const { const FNbtTag* V = At(Key); return V && V->Type == ENbtType::String ? V->Str : Else; } FMCRichText Rich(const TCHAR* Key) const { const FNbtTag* V = At(Key); return V ? MCHud_Text(*V) : FMCRichText(); }
	double Num(const TCHAR* Key, double Else) const { const FNbtTag* V = At(Key); if (V) switch (V->Type) { case ENbtType::Byte: return V->B; case ENbtType::Short: return V->S; case ENbtType::Int: return V->I; case ENbtType::Long: return (double)V->L; case ENbtType::Float: return V->F; case ENbtType::Double: return V->D; default: break; } return Else; }
	int32 Whole(const TCHAR* Key, int32 Else, int32 Most = MAX_int32) const { return (int32)FMath::Clamp(Num(Key, Else), 1.0, (double)Most); } bool Yes(const TCHAR* Key, bool bElse) const { return Num(Key, bElse) != 0; } FString Kind() const { return Bare(Text(TEXT("type"))); }
	template <typename F> void Each(const TCHAR* Key, F&& Do) const { const FNbtTag* V = At(Key); if (V && V->Type == ENbtType::List) { for (const auto& E : V->List) if (E) Do(*E); } else if (V) Do(*V); }
};
const FNbtTag* Known(const FNbtTag& T, const FRegs* Regs) { if (T.Type != ENbtType::String) return &T; const auto* All = Regs ? Regs->Find(TEXT("minecraft:dialog")) : nullptr; const auto* One = All ? All->FindByPredicate([Name = Bare(T.Str)](const TPair<FString, FNbtTag>& I) { return Bare(I.Key) == Name; }) : nullptr; return One ? &One->Value : nullptr; }
FMCDialogButton ReadButton(const FNbtTag& T) { const FIn In{ T }; FMCDialogButton B; B.Label = In.Rich(TEXT("label")); B.Tip = In.Rich(TEXT("tooltip")); B.W = In.Whole(TEXT("width"), 150, Widest); if (const FNbtTag* A = In.At(TEXT("action"))) B.Act = FMCAction::Read(*A); return B; }
FMCDialogPart ReadPart(const FNbtTag& T)
{
	using P = FMCDialogPart; static const TMap<FString, P::EKind> Kinds = { { TEXT("plain_message"), P::Text }, { TEXT("item"), P::Item }, { TEXT("boolean"), P::Tick }, { TEXT("number_range"), P::Slider }, { TEXT("single_option"), P::Choice }, { TEXT("text"), P::Line } }; const FIn In{ T }; P R; R.Kind = Kinds.FindRef(In.Kind()); R.Key = In.Text(TEXT("key")); R.W = In.Whole(TEXT("width"), 200, Widest); R.Says = In.Rich(R.Kind == P::Text ? TEXT("contents") : TEXT("label")); R.bLabel = In.Yes(TEXT("label_visible"), true);
	switch (R.Kind)
	{
	case P::Item:
		R.W = In.Whole(TEXT("width"), 16, 256); R.H = In.Whole(TEXT("height"), 16, 256); R.bCount = In.Yes(TEXT("show_decorations"), true); R.bTip = In.Yes(TEXT("show_tooltip"), true); if (const FNbtTag* I = In.At(TEXT("item"))) { const FIn Of{ *I }; R.Thing = MCItemModels::IdOf(I->Type == ENbtType::String ? I->Str : Of.Text(TEXT("id"))); R.Count = Of.Whole(TEXT("count"), 1, 99); }
		if (const FNbtTag* D = In.At(TEXT("description"))) { const FIn Of{ *D }; const bool bBoth = Of.At(TEXT("contents")) != nullptr; R.Says = bBoth ? Of.Rich(TEXT("contents")) : MCHud_Text(*D); R.SaysW = Of.Whole(TEXT("width"), 200, Widest); } break;
	case P::Tick: R.bOn = In.Yes(TEXT("initial"), false); R.IfOn = In.Text(TEXT("on_true"), R.IfOn); R.IfOff = In.Text(TEXT("on_false"), R.IfOff); break;
	case P::Slider: R.Format = In.Text(TEXT("label_format"), R.Format); R.From = (float)In.Num(TEXT("start"), 0); R.To = (float)In.Num(TEXT("end"), 0); R.Start = (float)In.Num(TEXT("initial"), (R.From + R.To) / 2); R.Step = (float)In.Num(TEXT("step"), 0); break;
	case P::Choice: In.Each(TEXT("options"), [&R](const FNbtTag& O) { const FIn Of{ O }; P::FOption N; N.Id = O.Type == ENbtType::String ? O.Str : Of.Text(TEXT("id")); N.Shown = Of.At(TEXT("display")) ? Of.Rich(TEXT("display")) : MCPlainText(N.Id); if (Of.Yes(TEXT("initial"), false) && !R.Chosen) R.Chosen = R.Options.Num(); R.Options.Add(MoveTemp(N)); }); break;
	case P::Line: R.First = In.Text(TEXT("initial")); R.MostLetters = In.Whole(TEXT("max_length"), 32); if (const FNbtTag* M = In.At(TEXT("multiline"))) { const FIn Of{ *M }; R.Kind = P::Lines; R.MostLines = Of.At(TEXT("max_lines")) ? Of.Whole(TEXT("max_lines"), 1) : 0; R.H = Of.At(TEXT("height")) ? Of.Whole(TEXT("height"), 1, 512) : FMath::Min(9 * FMath::Min(R.MostLines ? R.MostLines : 4, 56) + 8, 512); } break;
	default: break;
	}
	return R;
}
}
FMCAction FMCAction::Read(const FNbtTag& T)
{
	struct FKind { const TCHAR* Name; EDoes Does; const TCHAR* Text; const TCHAR* Tag; }; static const FKind All[] = { { TEXT("open_url"), OpenUrl, TEXT("url"), nullptr }, { TEXT("run_command"), Run, TEXT("command"), nullptr }, { TEXT("suggest_command"), Suggest, TEXT("command"), nullptr }, { TEXT("show_dialog"), ShowDialog, nullptr, TEXT("dialog") }, { TEXT("change_page"), Page, nullptr, nullptr }, { TEXT("copy_to_clipboard"), Copy, TEXT("value"), nullptr }, { TEXT("custom"), Custom, TEXT("id"), TEXT("payload") }, { TEXT("dynamic/run_command"), RunFilled, TEXT("template"), nullptr }, { TEXT("dynamic/custom"), CustomFilled, TEXT("id"), TEXT("additions") } };
	const FIn In{ T }; FMCAction R; const FString Kind = In.Kind(); for (const FKind& K : All) if (Kind == K.Name) { R.Does = K.Does; if (K.Text) R.Text = In.Text(K.Text); if (const FNbtTag* V = K.Tag ? In.At(K.Tag) : nullptr) R.Tag = *V; } return R;
}
void FMCAction::WriteCustom(FMCWriter& W, const FString& Id, const FNbtTag* Tag) { FMCWriter In; In.WriteByte(Tag ? (int8)Tag->Type : 0); if (Tag) MCTag_Write(In, *Tag); W.WriteUtf(Id); W.WriteVarInt(In.Data.Num()); W.WriteBytes(In.Data); }

bool FMCDialogData::Read(const FNbtTag& Named, const FRegistries* Regs, FMCDialogData& Out)
{
	const FNbtTag* T = Known(Named, Regs); if (!T) return false; const FIn In{ *T }; const FString Kind = In.Kind(); if (Kind.IsEmpty()) return false; FMCDialogData R; R.Title = In.Rich(TEXT("title")); R.ButtonTitle = In.At(TEXT("external_title")) ? In.Rich(TEXT("external_title")) : R.Title; R.bEscapes = In.Yes(TEXT("can_close_with_escape"), true); R.bPause = In.Yes(TEXT("pause"), true); const FString Then = In.Text(TEXT("after_action")); R.After = Then == TEXT("none") ? Stay : Then == TEXT("wait_for_response") ? Wait : Close;
	auto Add = [&R](const FNbtTag& P) { FMCDialogPart N = ReadPart(P); if (N.Kind != FMCDialogPart::Unknown) R.Parts.Add(MoveTemp(N)); }; In.Each(TEXT("body"), [&Add](const FNbtTag& P) { if (P.Type == ENbtType::List) { for (const auto& E : P.List) if (E) Add(*E); } else Add(P); }); In.Each(TEXT("inputs"), Add); auto Foot = [&](const TCHAR* Key) { if (const FNbtTag* B = In.At(Key)) R.Foot.Add(ReadButton(*B)); };
	R.Columns = In.Whole(TEXT("columns"), 2); R.GridW = In.Whole(TEXT("button_width"), 150, Widest); if (Kind == TEXT("notice")) { Foot(TEXT("action")); if (!R.Foot.Num()) R.Foot.AddDefaulted_GetRef().Label = MCPlainText(MCLang(TEXT("gui.ok"))); } else if (Kind == TEXT("confirmation")) { Foot(TEXT("yes")); Foot(TEXT("no")); } else Foot(TEXT("exit_action")); R.bLinks = Kind == TEXT("server_links"); if (Kind == TEXT("multi_action")) In.Each(TEXT("actions"), [&R](const FNbtTag& B) { R.Grid.Add(ReadButton(B)); });
	if (Kind == TEXT("dialog_list")) // a button for every one of them
	{
		auto Other = [&](const FNbtTag& D) { const FNbtTag* O = Known(D, Regs); if (!O) return; const FIn Of{ *O }; FMCDialogButton B; B.Label = Of.Rich(Of.At(TEXT("external_title")) ? TEXT("external_title") : TEXT("title")); B.W = R.GridW; B.Act.Does = FMCAction::ShowDialog; B.Act.Tag = *O; R.Grid.Add(MoveTemp(B)); };
		In.Each(TEXT("dialogs"), [&](const FNbtTag& D) { if (D.Type != ENbtType::String || !D.Str.StartsWith(TEXT("#"))) { Other(D); return; } const auto* Reg = Regs ? Regs->Find(TEXT("minecraft:dialog")) : nullptr; const TArray<int32>* Ids = GMCTags.Find(TEXT("minecraft:dialog"), D.Str.Mid(1)); if (Reg && Ids) for (const int32 I : *Ids) if (Reg->IsValidIndex(I)) Other((*Reg)[I].Value); });
	}
	Out = MoveTemp(R); return true;
}
bool FMCDialogData::FromServer(FMCReader& R, const FRegistries* Regs, FMCDialogData& Out, bool bByNumber)
{
	if (const int32 N = bByNumber ? R.ReadVarInt() : 0) { const auto* All = Regs ? Regs->Find(TEXT("minecraft:dialog")) : nullptr; return All && All->IsValidIndex(N - 1) && Read((*All)[N - 1].Value, Regs, Out); } FNbtTag T; FMCNbt_ReadTag(R, T, true); return Read(T, Regs, Out);
}
