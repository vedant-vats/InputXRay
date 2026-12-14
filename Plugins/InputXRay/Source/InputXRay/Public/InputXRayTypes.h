// Copyright (c) Input X-Ray contributors. MIT License, see LICENSE.

#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"
#include "UObject/SoftObjectPath.h"

namespace InputXRay
{
	/** Name for people: "BP_ThirdPersonPlayerController_C_0" -> "BP_ThirdPersonPlayerController". */
	inline FString ShortName(FString Name)
	{
		// Instance number: "_0", "_12".
		int32 Underscore = INDEX_NONE;
		if (Name.FindLastChar(TEXT('_'), Underscore) && Underscore > 0 && Underscore < Name.Len() - 1)
		{
			const FString Tail = Name.Mid(Underscore + 1);
			if (Tail.IsNumeric() && !Tail.Contains(TEXT(".")) && !Tail.Contains(TEXT("-")))
			{
				Name.LeftInline(Underscore);
			}
		}
		// Blueprint class suffix.
		Name.RemoveFromEnd(TEXT("_C"));
		return Name;
	}
}

/** One raw key or mouse-button event seen by a client's input preprocessor. */
struct FInputXRayRawKeyEvent
{
	double Time = 0.0;
	uint64 Frame = 0;
	FKey Key;
	bool bDown = true;
	bool bRepeat = false;
	uint32 UserIndex = 0;
	/** "Ctrl+Shift", empty when no modifier is held. */
	FString Modifiers;
	/** "Server", "Client 1", "Standalone"... */
	FString ClientLabel;
	/** True when this client's game viewport was going to receive the event (focus for keys, hover/capture for mouse). */
	bool bClientHasFocus = false;
	/** What had keyboard focus, in plain words. */
	FString FocusedWidget;
};

enum class EInputXRayStepState : uint8
{
	/** The key got through this step. */
	Passed,
	/** The key stopped here. This is the reason. */
	Blocked,
	/** Extra context, not a pass or a block. */
	Info,
	/** Still collecting (the key is held, or the frame has not been processed yet). */
	Pending,
	/** This step was not reached or could not be checked. */
	NotChecked,
};

/** One step a key press travels through, in plain words. */
struct FInputXRayStep
{
	FString Name;
	EInputXRayStepState State = EInputXRayStepState::Pending;
	/** One short value for the step card ("Space Bar", "Game and UI"). */
	FString Short;
	/** A few words on why the key stopped here (blocked steps only). */
	FString Reason;
	/** Why, for someone new to Unreal: one sentence, no engine terms (blocked steps only). */
	FString Plain;
	/** How to fix it, for someone new to Unreal: one sentence (blocked steps only). */
	FString PlainFix;
	/** One to three short sentences. */
	FString Text;
	/** Ways to fix it, one short line each (blocked steps only). */
	TArray<FString> Fixes;
	/** The asset to open to fix it, if there is one. */
	FSoftObjectPath Asset;
	/** True when the claim comes from something Input X-Ray saw happen, false when it is a deduction. */
	bool bProven = false;
};

/** What happened to one Enhanced Input action this key is mapped to. */
struct FInputXRayActionTrace
{
	FString ActionName;
	FSoftObjectPath ActionAsset;
	FString ContextName;
	FSoftObjectPath ContextAsset;
	/** Short trigger summary: "Hold 0.50 s", "Pressed", "none". */
	FString TriggerSummary;
	int32 ContextPriority = 0;

	/** True when the mapping made it into the player's live mapping list. */
	bool bMappingLive = false;
	/** Why the mapping is not live, or why it was ignored, in plain words. Empty when live. */
	FString MappingProblem;

	/** Bitmask of ETriggerEvent values seen while the key was held. */
	uint8 EventsSeen = 0;
	/** Longest time the action spent Ongoing/Triggered during this press (seconds, game time). */
	float MaxElapsedSeconds = 0.f;
	/** Plain-words description of the triggers on this mapping and action. */
	TArray<FString> TriggerNotes;
	/** Plain-words reason the triggers did not fire, when known. */
	FString TriggerProblem;

	/** Plain-words note about who listens for this action (input component bindings). */
	FString BindingNote;
	bool bHasBindingForSeenEvents = true;

	/** Bits match ETriggerEvent: Triggered=1, Started=2, Ongoing=4, Canceled=8, Completed=16. */
	static FString DescribeEvents(uint8 Mask)
	{
		static const TPair<uint8, const TCHAR*> Order[] = {
			{ 2, TEXT("Started") }, { 4, TEXT("Ongoing") }, { 1, TEXT("Triggered") }, { 16, TEXT("Completed") }, { 8, TEXT("Canceled") } };
		TArray<FString> Names;
		for (const TPair<uint8, const TCHAR*>& Entry : Order)
		{
			if (Mask & Entry.Key)
			{
				Names.Add(Entry.Value);
			}
		}
		return Names.Num() ? FString::Join(Names, TEXT(", ")) : FString(TEXT("none"));
	}
};

/** One added mapping context, for the context list. */
struct FInputXRayContextRow
{
	FString Name;
	FSoftObjectPath Asset;
	int32 Priority = 0;
	bool bMapsKey = false;
	bool bFilteredByInputMode = false;
	/** This context is where the key stopped (it hid the mapping, or it was skipped). */
	bool bBlocking = false;
};

/** Everything Input X-Ray knows about one key press. */
struct FInputXRayPress
{
	int32 Id = 0;
	FKey Key;
	FString ClientLabel;
	uint32 UserIndex = 0;
	double PressTime = 0.0;
	/** < 0 while the key is still held. */
	double ReleaseTime = -1.0;
	/** True while Input X-Ray is still collecting evidence for this press. */
	bool bOpen = true;
	/** True when at least one Enhanced Input action reached Triggered. */
	bool bFired = false;
	/** One sentence, the headline answer, in plain words. */
	FString Verdict;
	/** The action this press is about, for people ("Jump" for IA_Jump); empty when the key maps to nothing. */
	FString ActionLabel;
	TArray<FInputXRayStep> Steps;
	TArray<FInputXRayActionTrace> Actions;

	// Display state read at the press (nothing here decides the verdict).
	TArray<FInputXRayContextRow> Contexts;
	FString PlayerControllerName;
	FString PawnName;
	/** Unset when there was no player controller. */
	TOptional<bool> bInputEnabled;
	/** "Game and UI", "Default"; empty when unknown. */
	FString PlayerInputMode;
	/** True when the game viewport client is Common UI's. */
	bool bCommonUI = false;
	/** "Menu", "Game", "All"; empty when not read. */
	FString CommonUIMode;
	FString CommonUIMouseCapture;

	double GetHeldSeconds(double Now) const
	{
		return (ReleaseTime >= 0.0 ? ReleaseTime : Now) - PressTime;
	}
};
