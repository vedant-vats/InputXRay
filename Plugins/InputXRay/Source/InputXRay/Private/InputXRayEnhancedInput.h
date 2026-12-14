// Copyright (c) Input X-Ray contributors. MIT License, see LICENSE.

#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"
#include "UObject/WeakObjectPtr.h"

class APlayerController;
class UInputAction;
class UInputMappingContext;

/** One mapping context that is added for the player. */
struct FInputXRayContextInfo
{
	FString Name;
	TWeakObjectPtr<const UInputMappingContext> Context;
	int32 Priority = 0;
	/** Skipped because its input-mode query does not match the player's current input mode. */
	bool bFilteredByInputMode = false;
	/** Name of the context this one replaced through a platform redirect, if any. */
	FString RedirectedFrom;
	/** This context maps the pressed key. */
	bool bMapsKey = false;
};

/** Which rule kept a mapping from being live. */
enum class EInputXRayMappingProblem : uint8
{
	None,
	FilteredByInputMode,
	WrongKeyProfile,
	Remapped,
	HiddenByHigherPriority,
	NotYetLive,
};

/** What happened to one "key -> action" mapping for the pressed key. */
struct FInputXRayMappingFate
{
	TWeakObjectPtr<const UInputAction> Action;
	FString ActionName;
	FString ContextName;
	TWeakObjectPtr<const UInputMappingContext> Context;
	int32 ContextPriority = 0;
	/** The context whose consuming mapping hid this one, when that is the problem. */
	FString HiddenByContext;
	TWeakObjectPtr<const UInputMappingContext> HiddenByContextAsset;
	/** Short trigger summary: "Hold 0.50 s", "Pressed + Chord". */
	FString TriggerSummary;

	/** Found in the player's built mapping list (UEnhancedPlayerInput::EnhancedActionMappings). Ground truth. */
	bool bLive = false;
	/** The live mapping is flagged bShouldBeIgnored: the key was down when the mapping list was rebuilt. */
	bool bIgnoredUntilRelease = false;
	/** Why the mapping is not live, in plain words. */
	FString Problem;
	EInputXRayMappingProblem ProblemKind = EInputXRayMappingProblem::None;
	/** Set when Problem is a direct engine fact (context filtered, hidden, remapped), false when a deduction. */
	bool bProblemProven = true;
	/** Plain-words description of the triggers on the mapping and on the action. */
	TArray<FString> TriggerNotes;
	/** Chord actions this mapping waits for. */
	TArray<TWeakObjectPtr<const UInputAction>> ChordActions;
	/** Hold/tap thresholds found on the triggers, for the verdict. Negative when absent. */
	float HoldThreshold = -1.f;
	bool bHoldNeedsRelease = false;
	float TapThreshold = -1.f;
	bool bTriggersOnRelease = false;
	bool bTriggerWhenPaused = false;
};

/** Everything Enhanced Input knew about the pressed key at the moment it was pressed. */
struct FInputXRayMappingSnapshot
{
	bool bTaken = false;
	/** Empty when Enhanced Input is active for this player, otherwise why it is not. */
	FString Problem;
	FString PlayerInputClass;
	FString InputModeTags;
	bool bInputModeFilteringEnabled = false;
	/** Sorted the way the engine sorts them: highest priority first. */
	TArray<FInputXRayContextInfo> Contexts;
	TArray<FInputXRayMappingFate> Fates;
	/** Loaded mapping contexts that map the key but are not added for this player (a hint, not proof). */
	TArray<FString> UnaddedContextsWithKey;
};

/** What one action did while the key was held. */
struct FInputXRayActionSample
{
	uint8 EventsSeen = 0;
	float MaxElapsedSeconds = 0.f;
	bool bChordSeenTriggered = false;
	bool bPausedWhileHeld = false;
	TArray<FString> TriggerDebugStates;
};

namespace InputXRay
{
	/** Reads the player's mapping contexts and replays the engine's mapping rules for one key. */
	FInputXRayMappingSnapshot SnapshotMappings(const APlayerController* PlayerController, const FKey& Key);

	/** Samples the action instance for one frame. */
	void SampleAction(const APlayerController* PlayerController, const FInputXRayMappingFate& Fate, FInputXRayActionSample& InOutSample);

	/** Is the key flagged "ignore until released" on any live mapping right now? */
	bool IsKeyIgnoredUntilRelease(const APlayerController* PlayerController, const FKey& Key, const UInputAction* Action);

	/**
	 * Which input components in the player's input stack bind this action, in plain words.
	 * Returns false when nothing in the stack listens for any of the events in EventsMask.
	 */
	bool DescribeBindings(APlayerController* PlayerController, const UInputAction* Action, uint8 EventsMask, FString& OutNote);
}
