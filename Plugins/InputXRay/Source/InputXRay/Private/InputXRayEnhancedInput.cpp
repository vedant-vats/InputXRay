// Copyright (c) Input X-Ray contributors. MIT License, see LICENSE.

#include "InputXRayEnhancedInput.h"
#include "InputXRayTypes.h"

#include "Components/InputComponent.h"
#include "EnhancedActionKeyMapping.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputDeveloperSettings.h"
#include "EnhancedInputPlatformSettings.h"
#include "EnhancedInputSubsystems.h"
#include "EnhancedPlayerInput.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Misc/EngineVersionComparison.h"
#include "GameFramework/PlayerController.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "InputTriggers.h"
#include "PlayerMappableKeySettings.h"
#include "UObject/UObjectIterator.h"
#include "UObject/UnrealType.h"
#include "UserSettings/EnhancedInputUserSettings.h"

namespace InputXRay
{
	using FAppliedContextMap = TMap<TObjectPtr<const UInputMappingContext>, FAppliedInputContextData>;

	/**
	 * UEnhancedPlayerInput keeps the added contexts and the built mapping list in protected members.
	 * Both are UPROPERTYs, so read them through reflection, after checking their types.
	 */
	static const FAppliedContextMap* ReadAppliedContexts(const UEnhancedPlayerInput* PlayerInput)
	{
		const FMapProperty* Property = CastField<FMapProperty>(UEnhancedPlayerInput::StaticClass()->FindPropertyByName(TEXT("AppliedInputContextData")));
		const FStructProperty* ValueProperty = Property ? CastField<FStructProperty>(Property->ValueProp) : nullptr;
		if (!ValueProperty || ValueProperty->Struct->GetFName() != TEXT("AppliedInputContextData"))
		{
			return nullptr;
		}
		return Property->ContainerPtrToValuePtr<FAppliedContextMap>(PlayerInput);
	}

	static const TArray<FEnhancedActionKeyMapping>* ReadLiveMappings(const UEnhancedPlayerInput* PlayerInput)
	{
		const FArrayProperty* Property = CastField<FArrayProperty>(UEnhancedPlayerInput::StaticClass()->FindPropertyByName(TEXT("EnhancedActionMappings")));
		const FStructProperty* InnerProperty = Property ? CastField<FStructProperty>(Property->Inner) : nullptr;
		if (!InnerProperty || InnerProperty->Struct->GetFName() != TEXT("EnhancedActionKeyMapping"))
		{
			return nullptr;
		}
		return Property->ContainerPtrToValuePtr<TArray<FEnhancedActionKeyMapping>>(PlayerInput);
	}

	static const UEnhancedPlayerInput* GetEnhancedPlayerInput(const APlayerController* PlayerController)
	{
		return PlayerController ? Cast<UEnhancedPlayerInput>(PlayerController->PlayerInput) : nullptr;
	}

	static bool IsChord(const UInputTrigger* Trigger)
	{
		return Cast<const UInputTriggerChordAction>(Trigger) != nullptr;
	}

	static bool HasChord(const TArray<TObjectPtr<UInputTrigger>>& Triggers)
	{
		for (const UInputTrigger* Trigger : Triggers)
		{
			if (IsChord(Trigger))
			{
				return true;
			}
		}
		return false;
	}

	static void AddSummary(FInputXRayMappingFate& Fate, const FString& Part)
	{
		Fate.TriggerSummary = Fate.TriggerSummary.IsEmpty() ? Part : Fate.TriggerSummary + TEXT(" + ") + Part;
	}

	static void DescribeTrigger(const UInputTrigger* Trigger, bool bOnAction, FInputXRayMappingFate& Fate)
	{
		if (!Trigger)
		{
			return;
		}
		const TCHAR* Where = bOnAction ? TEXT("on the action") : TEXT("on the mapping");

		if (const UInputTriggerChordBlocker* Blocker = Cast<UInputTriggerChordBlocker>(Trigger))
		{
			AddSummary(Fate, TEXT("Chord blocker"));
			Fate.TriggerNotes.Add(FString::Printf(TEXT("Chord blocker (added by the engine): this mapping is blocked while %s is active, because another mapping uses the same key in a chord with it."),
				*GetNameSafe(Blocker->ChordAction)));
		}
		else if (const UInputTriggerChordAction* Chord = Cast<UInputTriggerChordAction>(Trigger))
		{
			Fate.ChordActions.Add(Chord->ChordAction.Get());
			AddSummary(Fate, FString::Printf(TEXT("Chord %s"), *GetNameSafe(Chord->ChordAction)));
			Fate.TriggerNotes.Add(FString::Printf(TEXT("Chord %s: only fires while %s is also active."), Where, *GetNameSafe(Chord->ChordAction)));
		}
		else if (const UInputTriggerHold* Hold = Cast<UInputTriggerHold>(Trigger))
		{
			Fate.HoldThreshold = FMath::Max(Fate.HoldThreshold, Hold->HoldTimeThreshold);
			AddSummary(Fate, FString::Printf(TEXT("Hold %.2f s"), Hold->HoldTimeThreshold));
			Fate.TriggerNotes.Add(FString::Printf(TEXT("Hold %s: fires after the key is held %.2f s%s."), Where, Hold->HoldTimeThreshold, Hold->bIsOneShot ? TEXT(" (once)") : TEXT(", then every frame")));
		}
		else if (const UInputTriggerHoldAndRelease* HoldRelease = Cast<UInputTriggerHoldAndRelease>(Trigger))
		{
			Fate.HoldThreshold = FMath::Max(Fate.HoldThreshold, HoldRelease->HoldTimeThreshold);
			Fate.bHoldNeedsRelease = true;
			AddSummary(Fate, FString::Printf(TEXT("Hold and Release %.2f s"), HoldRelease->HoldTimeThreshold));
			Fate.TriggerNotes.Add(FString::Printf(TEXT("Hold And Release %s: fires on release, if the key was held at least %.2f s."), Where, HoldRelease->HoldTimeThreshold));
		}
		else if (const UInputTriggerTap* Tap = Cast<UInputTriggerTap>(Trigger))
		{
			Fate.TapThreshold = Tap->TapReleaseTimeThreshold;
			AddSummary(Fate, FString::Printf(TEXT("Tap %.2f s"), Tap->TapReleaseTimeThreshold));
			Fate.TriggerNotes.Add(FString::Printf(TEXT("Tap %s: fires only if the key is released within %.2f s."), Where, Tap->TapReleaseTimeThreshold));
		}
		else if (Cast<UInputTriggerReleased>(Trigger))
		{
			Fate.bTriggersOnRelease = true;
			AddSummary(Fate, TEXT("Released"));
			Fate.TriggerNotes.Add(FString::Printf(TEXT("Released %s: fires when the key is released, not when it is pressed."), Where));
		}
		else if (Cast<UInputTriggerPressed>(Trigger))
		{
			AddSummary(Fate, TEXT("Pressed"));
			Fate.TriggerNotes.Add(FString::Printf(TEXT("Pressed %s: fires once when the key goes down."), Where));
		}
		else if (Cast<UInputTriggerDown>(Trigger))
		{
			AddSummary(Fate, TEXT("Down"));
			Fate.TriggerNotes.Add(FString::Printf(TEXT("Down %s: fires every frame while the key is down."), Where));
		}
		else if (const UInputTriggerPulse* Pulse = Cast<UInputTriggerPulse>(Trigger))
		{
			AddSummary(Fate, FString::Printf(TEXT("Pulse %.2f s"), Pulse->Interval));
			Fate.TriggerNotes.Add(FString::Printf(TEXT("Pulse %s: fires every %.2f s while held%s."), Where, Pulse->Interval, Pulse->bTriggerOnStart ? TEXT(", starting on press") : TEXT("")));
		}
		else if (Cast<UInputTriggerCombo>(Trigger))
		{
			AddSummary(Fate, TEXT("Combo"));
			Fate.TriggerNotes.Add(FString::Printf(TEXT("Combo %s: fires only after its sequence of other actions completes in time."), Where));
		}
		else
		{
			AddSummary(Fate, InputXRay::ShortName(Trigger->GetClass()->GetName()));
			Fate.TriggerNotes.Add(FString::Printf(TEXT("%s %s (custom trigger)."), *Trigger->GetClass()->GetName(), Where));
		}
	}

	static void DescribeTriggers(const FEnhancedActionKeyMapping& Mapping, FInputXRayMappingFate& Fate)
	{
		for (const UInputTrigger* Trigger : Mapping.Triggers)
		{
			DescribeTrigger(Trigger, /*bOnAction*/ false, Fate);
		}
		if (const UInputAction* Action = Mapping.Action)
		{
			for (const UInputTrigger* Trigger : Action->Triggers)
			{
				DescribeTrigger(Trigger, /*bOnAction*/ true, Fate);
			}
			Fate.bTriggerWhenPaused = Action->bTriggerWhenPaused;
		}
		if (Fate.TriggerNotes.IsEmpty())
		{
			Fate.TriggerNotes.Add(TEXT("No triggers: fires every frame the key is down."));
			Fate.TriggerSummary = TEXT("None (fires while down)");
		}
	}

	FInputXRayMappingSnapshot SnapshotMappings(const APlayerController* PlayerController, const FKey& Key)
	{
		FInputXRayMappingSnapshot Snapshot;
		Snapshot.bTaken = true;

		const UPlayerInput* PlainPlayerInput = PlayerController ? PlayerController->PlayerInput.Get() : nullptr;
		if (!PlainPlayerInput)
		{
			Snapshot.Problem = TEXT("The player controller has no PlayerInput yet.");
			return Snapshot;
		}
		Snapshot.PlayerInputClass = PlainPlayerInput->GetClass()->GetName();

		const UEnhancedPlayerInput* PlayerInput = Cast<UEnhancedPlayerInput>(PlainPlayerInput);
		if (!PlayerInput)
		{
			Snapshot.Problem = FString::Printf(TEXT("PlayerInput is %s, not EnhancedPlayerInput. Enhanced Input is not running."),
				*Snapshot.PlayerInputClass);
			return Snapshot;
		}

		const FAppliedContextMap* Applied = ReadAppliedContexts(PlayerInput);
		const TArray<FEnhancedActionKeyMapping>* LiveMappings = ReadLiveMappings(PlayerInput);
		if (!Applied || !LiveMappings)
		{
			Snapshot.Problem = TEXT("Couldn't read the mapping contexts. This engine version may have renamed them.");
			return Snapshot;
		}

		const UEnhancedInputDeveloperSettings* Settings = GetDefault<UEnhancedInputDeveloperSettings>();
		const FGameplayTagContainer& InputMode = PlayerInput->GetCurrentInputMode();
		Snapshot.bInputModeFilteringEnabled = Settings->bEnableInputModeFiltering;
		Snapshot.InputModeTags = InputMode.IsEmpty() ? FString(TEXT("no tags")) : InputMode.ToStringSimple();

		const ULocalPlayer* LocalPlayer = PlayerController->GetLocalPlayer();
		const UEnhancedInputLocalPlayerSubsystem* Subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(LocalPlayer);
		const UEnhancedInputUserSettings* UserSettings = Subsystem ? Subsystem->GetUserSettings() : nullptr;
		const UEnhancedPlayerMappableKeyProfile* Profile = UserSettings ? UserSettings->GetActiveKeyProfile() : nullptr;
		const FString ProfileId = Profile ? Profile->GetProfileIdString() : FString();

		// The rest follows IEnhancedInputSubsystemInterface::RebuildControlMappings (UE 5.7), for this one key.
		FAppliedContextMap Ordered = *Applied;
		TMap<const UInputMappingContext*, const UInputMappingContext*> RedirectedFrom;
		if (UEnhancedInputPlatformSettings* PlatformSettings = UEnhancedInputPlatformSettings::Get())
		{
			TMap<TObjectPtr<const UInputMappingContext>, TObjectPtr<const UInputMappingContext>> Redirects;
			PlatformSettings->GetAllMappingContextRedirects(Redirects);
			for (const TPair<TObjectPtr<const UInputMappingContext>, TObjectPtr<const UInputMappingContext>>& Redirect : Redirects)
			{
				if (!Redirect.Key || !Redirect.Value)
				{
					continue;
				}
				if (const FAppliedInputContextData* Data = Ordered.Find(Redirect.Key))
				{
					const FAppliedInputContextData Copy = *Data;
					Ordered.Remove(Redirect.Key);
					Ordered.Add(Redirect.Value, Copy);
					RedirectedFrom.Add(Redirect.Value, Redirect.Key);
				}
			}
		}
		Ordered.ValueSort([](const FAppliedInputContextData& A, const FAppliedInputContextData& B) { return A.Priority > B.Priority; });

		struct FConsumer
		{
			FString ActionName;
			FString ContextName;
			int32 Priority = 0;
			const UInputMappingContext* Context = nullptr;
		};
		// The first consuming mapping of this key, in priority order. Lower contexts lose the key to it.
		TOptional<FConsumer> KeyConsumedBy;

		for (const TPair<TObjectPtr<const UInputMappingContext>, FAppliedInputContextData>& Pair : Ordered)
		{
			const UInputMappingContext* Context = Pair.Key;
			if (!Context)
			{
				continue;
			}

			FInputXRayContextInfo& Info = Snapshot.Contexts.AddDefaulted_GetRef();
			Info.Name = Context->GetName();
			Info.Context = Context;
			Info.Priority = Pair.Value.Priority;
			if (const UInputMappingContext* const* From = RedirectedFrom.Find(Context))
			{
				Info.RedirectedFrom = GetNameSafe(*From);
			}
			Info.bFilteredByInputMode = Snapshot.bInputModeFilteringEnabled
				&& Context->ShouldFilterMappingByInputMode()
				&& !Context->GetInputModeQuery().Matches(InputMode);

			TOptional<FConsumer> ContextConsumes;
#if UE_VERSION_OLDER_THAN(5, 7, 0)
			// Before 5.7 a context has one set of mappings for every key profile.
			const TArray<FEnhancedActionKeyMapping>& ContextMappings = Context->GetMappings();
#else
			const TArray<FEnhancedActionKeyMapping>& ContextMappings = Context->GetMappingsForProfile(ProfileId);
#endif
			for (const FEnhancedActionKeyMapping& Mapping : ContextMappings)
			{
				const UInputAction* Action = Mapping.Action;
				if (!Action)
				{
					continue;
				}

				const UPlayerMappableKeySettings* KeySettings = Mapping.GetPlayerMappableKeySettings();
				const bool bWrongProfile = KeySettings && Profile && !KeySettings->SupportedKeyProfileIds.IsEmpty()
					&& !KeySettings->SupportedKeyProfileIds.Contains(ProfileId);

				TArray<FKey> Keys;
				if (!bWrongProfile && Profile && Settings->bEnableUserSettings)
				{
					Profile->GetPlayerMappedKeysForRebuildControlMappings(Mapping, Keys);
				}
				if (Keys.IsEmpty())
				{
					Keys.Add(Mapping.Key);
				}

				const bool bMapsKey = Keys.Contains(Key);
				if (Mapping.Key != Key && !bMapsKey)
				{
					continue;
				}

				Info.bMapsKey = true;
				FInputXRayMappingFate& Fate = Snapshot.Fates.AddDefaulted_GetRef();
				Fate.Action = Action;
				Fate.ActionName = Action->GetName();
				Fate.ContextName = Info.Name;
				Fate.Context = Context;
				Fate.ContextPriority = Info.Priority;
				DescribeTriggers(Mapping, Fate);

				if (Info.bFilteredByInputMode)
				{
					Fate.ProblemKind = EInputXRayMappingProblem::FilteredByInputMode;
					Fate.Problem = FString::Printf(TEXT("%s is skipped: its input mode query doesn't match (%s)."),
						*Info.Name, *Snapshot.InputModeTags);
					continue;
				}
				if (bWrongProfile)
				{
					Fate.ProblemKind = EInputXRayMappingProblem::WrongKeyProfile;
					Fate.Problem = FString::Printf(TEXT("Only for key profiles %s. Active profile: '%s'."),
						*FString::Join(KeySettings->SupportedKeyProfileIds, TEXT(", ")), *ProfileId);
					continue;
				}
				if (!bMapsKey)
				{
					TArray<FString> KeyNames;
					for (const FKey& Mapped : Keys)
					{
						KeyNames.Add(Mapped.GetDisplayName().ToString());
					}
					Fate.ProblemKind = EInputXRayMappingProblem::Remapped;
					Fate.Problem = FString::Printf(TEXT("Key settings remap %s to %s."),
						*Fate.ActionName, *FString::Join(KeyNames, TEXT(", ")));
					continue;
				}
				if (KeyConsumedBy.IsSet())
				{
					const FConsumer& Consumer = KeyConsumedBy.GetValue();
					Fate.HiddenByContext = Consumer.ContextName;
					Fate.HiddenByContextAsset = Consumer.Context;
					Fate.ProblemKind = EInputXRayMappingProblem::HiddenByHigherPriority;
					Fate.Problem = FString::Printf(TEXT("Hidden by %s in %s (priority %d), which consumes the key.%s"),
						*Consumer.ActionName, *Consumer.ContextName, Consumer.Priority,
						Consumer.Priority == Info.Priority ? TEXT(" Same priority, so the winner is undefined.") : TEXT(""));
					continue;
				}

				// Chorded actions never consume the key, or they would hide the action they chord with.
				if (!ContextConsumes.IsSet() && Action->bConsumeInput && !HasChord(Action->Triggers) && !HasChord(Mapping.Triggers))
				{
					ContextConsumes = FConsumer{ Fate.ActionName, Info.Name, Info.Priority, Context };
				}
			}

			// A context's own mappings never hide each other; consumption takes effect for the contexts below.
			if (!KeyConsumedBy.IsSet() && ContextConsumes.IsSet())
			{
				KeyConsumedBy = ContextConsumes;
			}
		}

		// Ground truth: the player's built mapping list.
		TSet<const UInputAction*> LiveActionsForKey;
		for (const FEnhancedActionKeyMapping& Live : *LiveMappings)
		{
			if (Live.Key == Key && Live.Action)
			{
				LiveActionsForKey.Add(Live.Action.Get());
			}
		}

		for (FInputXRayMappingFate& Fate : Snapshot.Fates)
		{
			const bool bFoundLive = LiveActionsForKey.Contains(Fate.Action.Get());
			if (Fate.Problem.IsEmpty())
			{
				Fate.bLive = bFoundLive;
				if (!bFoundLive)
				{
					Fate.ProblemKind = EInputXRayMappingProblem::NotYetLive;
					Fate.Problem = TEXT("Should be live, but isn't in the mapping list yet. A context may have just changed.");
					Fate.bProblemProven = false;
				}
			}
		}

		// Live mappings for the key that no added context explains (for example contexts changed this frame).
		for (const FEnhancedActionKeyMapping& Live : *LiveMappings)
		{
			if (Live.Key != Key || !Live.Action)
			{
				continue;
			}
			const bool bKnown = Snapshot.Fates.ContainsByPredicate([&Live](const FInputXRayMappingFate& Fate)
			{
				return Fate.bLive && Fate.Action.Get() == Live.Action;
			});
			if (!bKnown)
			{
				FInputXRayMappingFate& Fate = Snapshot.Fates.AddDefaulted_GetRef();
				Fate.Action = Live.Action.Get();
				Fate.ActionName = Live.Action->GetName();
				Fate.ContextName = TEXT("(a context that is no longer added)");
				Fate.bLive = true;
				DescribeTriggers(Live, Fate);
			}
		}

		for (FInputXRayMappingFate& Fate : Snapshot.Fates)
		{
			if (Fate.bLive)
			{
				Fate.bIgnoredUntilRelease = IsKeyIgnoredUntilRelease(PlayerController, Key, Fate.Action.Get());
			}
		}

		// Hint: loaded contexts that map the key but were never added for this player.
		if (Snapshot.Fates.IsEmpty())
		{
			for (TObjectIterator<UInputMappingContext> It; It; ++It)
			{
				const UInputMappingContext* Context = *It;
				if (Context->HasAnyFlags(RF_ClassDefaultObject) || Applied->Contains(Context))
				{
					continue;
				}
				for (const FEnhancedActionKeyMapping& Mapping : Context->GetMappings())
				{
					if (Mapping.Key == Key && Mapping.Action)
					{
						Snapshot.UnaddedContextsWithKey.AddUnique(FString::Printf(TEXT("%s (maps it to %s)"), *Context->GetName(), *Mapping.Action->GetName()));
					}
				}
			}
		}

		return Snapshot;
	}

	bool IsKeyIgnoredUntilRelease(const APlayerController* PlayerController, const FKey& Key, const UInputAction* Action)
	{
		const UEnhancedPlayerInput* PlayerInput = GetEnhancedPlayerInput(PlayerController);
		const TArray<FEnhancedActionKeyMapping>* LiveMappings = PlayerInput ? ReadLiveMappings(PlayerInput) : nullptr;
		if (!LiveMappings)
		{
			return false;
		}
		for (const FEnhancedActionKeyMapping& Live : *LiveMappings)
		{
			if (Live.Key == Key && Live.Action == Action && Live.bShouldBeIgnored)
			{
				return true;
			}
		}
		return false;
	}

	void SampleAction(const APlayerController* PlayerController, const FInputXRayMappingFate& Fate, FInputXRayActionSample& InOutSample)
	{
		const UEnhancedPlayerInput* PlayerInput = GetEnhancedPlayerInput(PlayerController);
		const UInputAction* Action = Fate.Action.Get();
		if (!PlayerInput || !Action)
		{
			return;
		}

		if (const UWorld* World = PlayerController->GetWorld())
		{
			InOutSample.bPausedWhileHeld |= World->IsPaused();
		}

		if (const FInputActionInstance* Instance = PlayerInput->FindActionInstanceData(Action))
		{
			InOutSample.EventsSeen |= static_cast<uint8>(Instance->GetTriggerEvent());
			InOutSample.MaxElapsedSeconds = FMath::Max(InOutSample.MaxElapsedSeconds, Instance->GetElapsedTime());

			TArray<FString> DebugStates;
			for (const UInputTrigger* Trigger : Instance->GetTriggers())
			{
				const FString State = Trigger ? Trigger->GetDebugState() : FString();
				if (!State.IsEmpty())
				{
					DebugStates.Add(State);
				}
			}
			if (DebugStates.Num())
			{
				InOutSample.TriggerDebugStates = MoveTemp(DebugStates);
			}
		}

		for (const TWeakObjectPtr<const UInputAction>& Chord : Fate.ChordActions)
		{
			if (const FInputActionInstance* ChordInstance = Chord.IsValid() ? PlayerInput->FindActionInstanceData(Chord.Get()) : nullptr)
			{
				InOutSample.bChordSeenTriggered |= EnumHasAnyFlags(ChordInstance->GetTriggerEvent(), ETriggerEvent::Triggered);
			}
		}
	}

	/** APlayerController::BuildInputStack is protected; a member pointer named through a subclass may call it. */
	struct FPlayerControllerAccess : public APlayerController
	{
		static void BuildStack(APlayerController& PlayerController, TArray<UInputComponent*>& OutStack)
		{
			void (APlayerController::*Build)(TArray<UInputComponent*>&) = &FPlayerControllerAccess::BuildInputStack;
			(PlayerController.*Build)(OutStack);
		}
	};

	bool DescribeBindings(APlayerController* PlayerController, const UInputAction* Action, uint8 EventsMask, FString& OutNote)
	{
		if (!PlayerController || !Action)
		{
			OutNote.Reset();
			return true;
		}

		TArray<UInputComponent*> Stack;
		FPlayerControllerAccess::BuildStack(*PlayerController, Stack);

		// The stack is processed from the last element to the first; a component with Block Input stops the rest.
		TArray<FString> Listening;
		TArray<FString> BlockedListening;
		FString Blocker;
		bool bListensForSeenEvent = false;
		TSet<const UInputComponent*> InStack;
		for (int32 Index = Stack.Num() - 1; Index >= 0; --Index)
		{
			const UInputComponent* Component = Stack[Index];
			if (!Component)
			{
				continue;
			}
			InStack.Add(Component);
			if (const UEnhancedInputComponent* EnhancedComponent = Cast<UEnhancedInputComponent>(Component))
			{
				for (const TUniquePtr<FEnhancedInputActionEventBinding>& Binding : EnhancedComponent->GetActionEventBindings())
				{
					if (!Binding || Binding->GetAction() != Action)
					{
						continue;
					}
					const FString Entry = FString::Printf(TEXT("%s on %s"), *UE::Input::LexToString(Binding->GetTriggerEvent()), *InputXRay::ShortName(GetNameSafe(Component->GetOwner())));
					if (Blocker.IsEmpty())
					{
						Listening.AddUnique(Entry);
						bListensForSeenEvent |= (static_cast<uint8>(Binding->GetTriggerEvent()) & EventsMask) != 0;
					}
					else
					{
						BlockedListening.AddUnique(Entry);
					}
				}
			}
			if (Component->bBlockInput && Blocker.IsEmpty())
			{
				Blocker = FString::Printf(TEXT("%s on %s"), *InputXRay::ShortName(Component->GetName()), *InputXRay::ShortName(GetNameSafe(Component->GetOwner())));
			}
		}

		// Components in this world that bind the action but are not in the player's input stack.
		TArray<FString> OffStack;
		const UWorld* World = PlayerController->GetWorld();
		for (TObjectIterator<UEnhancedInputComponent> It; It; ++It)
		{
			const UEnhancedInputComponent* Component = *It;
			if (Component->GetWorld() != World || InStack.Contains(Component) || Component->HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject))
			{
				continue;
			}
			for (const TUniquePtr<FEnhancedInputActionEventBinding>& Binding : Component->GetActionEventBindings())
			{
				if (Binding && Binding->GetAction() == Action)
				{
					OffStack.AddUnique(InputXRay::ShortName(GetNameSafe(Component->GetOwner())));
					break;
				}
			}
		}

		TArray<FString> Parts;
		if (Listening.Num())
		{
			Parts.Add(FString::Printf(TEXT("Bound: %s."), *FString::Join(Listening, TEXT("; "))));
		}
		if (BlockedListening.Num())
		{
			Parts.Add(FString::Printf(TEXT("%s blocks input, so these never run: %s."), *Blocker, *FString::Join(BlockedListening, TEXT("; "))));
		}
		if (OffStack.Num())
		{
			Parts.Add(FString::Printf(TEXT("%s binds it, but is not in the input stack (not possessed, or input not enabled)."),
				*FString::Join(OffStack, TEXT(", "))));
		}
		if (Parts.IsEmpty())
		{
			Parts.Add(FString::Printf(TEXT("Nothing binds %s in this world."), *Action->GetName()));
		}
		OutNote = FString::Join(Parts, TEXT(" "));
		return bListensForSeenEvent;
	}
}
