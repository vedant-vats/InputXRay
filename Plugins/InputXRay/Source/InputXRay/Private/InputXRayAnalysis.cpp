// Copyright (c) Input X-Ray contributors. MIT License, see LICENSE.

#include "InputXRayAnalysis.h"

#include "InputAction.h"
#include "InputCoreTypes.h"
#include "InputMappingContext.h"
#include "InputXRayKeyProcessor.h"
#include "InputXRayPressWork.h"
#include "InputXRaySlateRouting.h"

// Every step carries two kinds of text:
//  - Plain / PlainFix: for someone in their first month of Unreal. One sentence each, no engine terms.
//  - Short / Reason / Text / Fixes: the technical detail shown under "Show details".
// The checks themselves (which step stopped the key) are the same for both.

namespace InputXRay
{
	static FInputXRayStep& AddStep(FInputXRayPress& Press, const TCHAR* Name, EInputXRayStepState State, bool bProven, FString Short, FString Text)
	{
		FInputXRayStep& Step = Press.Steps.AddDefaulted_GetRef();
		Step.Name = Name;
		Step.State = State;
		Step.bProven = bProven;
		Step.Short = MoveTemp(Short);
		Step.Text = MoveTemp(Text);
		return Step;
	}

	/** Fills the parts of a blocked step that say why and how to fix it. */
	static void Explain(FInputXRayStep& Step, FString Reason, FString Plain, FString PlainFix, TArray<FString> Fixes = {}, const UObject* Asset = nullptr)
	{
		Step.Reason = MoveTemp(Reason);
		Step.Plain = MoveTemp(Plain);
		Step.PlainFix = MoveTemp(PlainFix);
		Step.Fixes = MoveTemp(Fixes);
		if (Asset)
		{
			Step.Asset = FSoftObjectPath(Asset);
		}
	}

	/** For a step after the one that stopped (or is still waiting for) the key. */
	static void AddNotReached(FInputXRayPress& Press, const TCHAR* Name)
	{
		bool bWaiting = false;
		for (const FInputXRayStep& Step : Press.Steps)
		{
			bWaiting |= Step.State == EInputXRayStepState::Pending;
		}
		AddStep(Press, Name, bWaiting ? EInputXRayStepState::Pending : EInputXRayStepState::NotChecked, true,
			bWaiting ? TEXT("Waiting") : TEXT("Never reached"),
			bWaiting ? TEXT("Waiting for the step above.") : TEXT("Never reached."));
	}

	/** "IA_Jump" -> "Jump". */
	static FString FriendlyAction(const FString& ActionName)
	{
		FString Name = ShortName(ActionName);
		Name.RemoveFromStart(TEXT("IA_"));
		return Name;
	}

	/** "the game window", or "the game window (Client 1)" when several clients run. Fixes "the Game game window". */
	static FString GameWindow(const FInputXRayClientContext& Client)
	{
		return Client.ClientLabel.IsEmpty() || Client.ClientLabel == TEXT("Game")
			? FString(TEXT("the game window"))
			: FString::Printf(TEXT("the game window (%s)"), *Client.ClientLabel);
	}

	static bool IsDownPhase(FName Phase)
	{
		static const FName KeyDown(TEXT("OnKeyDown"));
		static const FName MouseDown(TEXT("OnMouseButtonDown"));
		static const FName DoubleClick(TEXT("OnMouseButtonDoubleClick"));
		return Phase == KeyDown || Phase == MouseDown || Phase == DoubleClick;
	}

	/** "SButton 'Play' in WBP_PauseMenu" -> "WBP_PauseMenu"; the whole description when it has no owner. */
	static FString WidgetOwner(const FString& Description)
	{
		const int32 In = Description.Find(TEXT(" in "), ESearchCase::CaseSensitive, ESearchDir::FromEnd);
		return In != INDEX_NONE ? Description.Mid(In + 4) : Description;
	}

	/** Step 3: input preprocessors. Returns false when the key stopped here. */
	static bool AnalyzePreprocessors(FInputXRayPressWork& Work)
	{
		FInputXRayPress& Press = *Work.Press;
		const TCHAR* Name = TEXT("Input preprocessors");
		const FString KeyName = Press.Key.GetDisplayName().ToString();

		if (!Work.Routing.IsValid())
		{
			AddStep(Press, Name, EInputXRayStepState::NotChecked, false, TEXT("Not watched"), FInputXRaySlateRouting::IsAvailable()
				? FString(TEXT("Slate didn't report this press."))
				: FString(TEXT("Slate debugging is compiled out of this build.")));
			return true;
		}

		const FInputXRayRoutingRecord& Routing = *Work.Routing;
		if (Routing.bConsumedByPreprocessor && Routing.ConsumedByPreprocessor != FInputXRayKeyProcessor::DebugName)
		{
			const bool bNamed = !Routing.ConsumedByPreprocessor.IsEmpty();
			FInputXRayStep& Step = AddStep(Press, Name, EInputXRayStepState::Blocked, true,
				bNamed ? Routing.ConsumedByPreprocessor : FString(TEXT("A plugin")),
				bNamed ? FString::Printf(TEXT("Preprocessor '%s' consumed the key."), *Routing.ConsumedByPreprocessor)
				       : FString(TEXT("A preprocessor with no debug name consumed the key.")));
			Explain(Step, TEXT("A plugin took it"),
				FString::Printf(TEXT("A plugin grabbed %s before your game could see it."), *KeyName),
				bNamed ? FString::Printf(TEXT("Find the plugin called '%s' and stop it using %s."), *Routing.ConsumedByPreprocessor, *KeyName)
				       : FString(TEXT("Turn off plugins that read keys (camera or debug tools) and try again.")),
				{ TEXT("Change that plugin so it ignores this key."), TEXT("Turn that plugin off.") });
			return false;
		}

		AddStep(Press, Name, EInputXRayStepState::Passed, true, TEXT("None took it"), TEXT("No preprocessor consumed it."));
		return true;
	}

	enum class ESlateOutcome : uint8 { ReachedViewport, Blocked, Pending, Unknown };

	/** Step 4: Slate widgets, from the recorded routing. */
	static ESlateOutcome AnalyzeWidgets(FInputXRayPressWork& Work, const FInputXRayClientContext& Client)
	{
		FInputXRayPress& Press = *Work.Press;
		const TCHAR* Name = TEXT("Slate widgets");
		const FString KeyName = Press.Key.GetDisplayName().ToString();

		if (!Work.Routing.IsValid())
		{
			AddStep(Press, Name, EInputXRayStepState::NotChecked, false, TEXT("Not watched"), TEXT("Slate routing wasn't recorded."));
			return ESlateOutcome::Unknown;
		}

		const FInputXRayRoutingRecord& Routing = *Work.Routing;
		if (!Routing.bComplete)
		{
			AddStep(Press, Name, EInputXRayStepState::Pending, true, TEXT("Routing"), TEXT("Slate is still routing the key."));
			return ESlateOutcome::Pending;
		}

		int32 ViewportVisit = INDEX_NONE;
		int32 FirstHandled = INDEX_NONE;
		for (int32 Index = 0; Index < Routing.Visits.Num(); ++Index)
		{
			const FInputXRayWidgetVisit& Visit = Routing.Visits[Index];
			if (ViewportVisit == INDEX_NONE && Visit.Widget == Client.ViewportWidget && IsDownPhase(Visit.Phase) && !Visit.bDisabled)
			{
				ViewportVisit = Index;
			}
			if (FirstHandled == INDEX_NONE && Visit.bHandled)
			{
				FirstHandled = Index;
			}
		}

		// A widget said Handled before the game viewport got its turn: Slate stops routing there.
		if (FirstHandled != INDEX_NONE && (ViewportVisit == INDEX_NONE || FirstHandled < ViewportVisit)
			&& Routing.Visits[FirstHandled].Widget != Client.ViewportWidget)
		{
			const FInputXRayWidgetVisit& Handler = Routing.Visits[FirstHandled];
			const bool bInsideGame = Handler.Ancestors.Contains(Client.ViewportWidget);
			if (bInsideGame)
			{
				const FString Owner = WidgetOwner(Handler.Description);
				FInputXRayStep& Step = AddStep(Press, Name, EInputXRayStepState::Blocked, true, Owner, FString::Printf(
					TEXT("%s returned Handled from %s. Slate stopped there."), *Handler.Description, *Handler.Phase.ToString()));
				Explain(Step, TEXT("A UI widget used it"),
					FString::Printf(TEXT("Your on-screen UI (%s) used %s, so the game never got it."), *Owner, *KeyName),
					TEXT("Close that UI first, or untick Is Focusable on its buttons."),
					{ TEXT("Untick Is Focusable on the widget."), TEXT("Call Set Input Mode Game Only when the menu closes."), TEXT("Hide or remove that UI while playing.") });
			}
			else
			{
				FInputXRayStep& Step = AddStep(Press, Name, EInputXRayStepState::Blocked, true, TEXT("Editor"), FString::Printf(
					TEXT("Editor widget %s returned Handled from %s."), *Handler.Description, *Handler.Phase.ToString()));
				Explain(Step, TEXT("An editor shortcut used it"),
					FString::Printf(TEXT("The editor used %s as a shortcut before your game got it."), *KeyName),
					TEXT("Use a different key, or change the shortcut in Editor Preferences > Keyboard Shortcuts."),
					{ TEXT("Remove the clashing editor shortcut."), TEXT("Bind the action to another key.") });
			}
			return ESlateOutcome::Blocked;
		}

		if (ViewportVisit != INDEX_NONE)
		{
			AddStep(Press, Name, EInputXRayStepState::Passed, true, TEXT("No widget took it"), FString::Printf(
				TEXT("The game viewport got it in %s."), *Routing.Visits[ViewportVisit].Phase.ToString()));
			return ESlateOutcome::ReachedViewport;
		}

		for (const FInputXRayWidgetVisit& Visit : Routing.Visits)
		{
			if (Visit.Widget == Client.ViewportWidget && Visit.bDisabled)
			{
				FInputXRayStep& Step = AddStep(Press, Name, EInputXRayStepState::Blocked, true, TEXT("Game view off"),
					TEXT("The game viewport widget is disabled. Slate skipped it."));
				Explain(Step, TEXT("Game view switched off"),
					TEXT("The game view was switched off, so it ignored the key."),
					TEXT("Look for code that disables the game viewport and turn it back on."));
				return ESlateOutcome::Blocked;
			}
		}

		FInputXRayStep& Step = AddStep(Press, Name, EInputXRayStepState::Blocked, true, TEXT("Never offered"), FString::Printf(
			TEXT("Slate offered the key to %d widget(s), never to the game viewport."), Routing.Visits.Num()));
		Explain(Step, TEXT("Never reached the game"),
			FString::Printf(TEXT("%s never reached %s."), *KeyName, *GameWindow(Client)),
			TEXT("Click inside the game window, then press the key again."));
		return ESlateOutcome::Blocked;
	}

	/** "UI Only (Input will only be consumed by the UI, not the player!)" -> "UI Only". */
	static FString ShortInputMode(const FString& DebugName)
	{
		int32 Paren = INDEX_NONE;
		return DebugName.FindChar(TEXT('('), Paren) ? DebugName.Left(Paren).TrimEnd() : DebugName;
	}

	/** Info step: the input modes in force when the key arrived. */
	static void AddInputModeStep(FInputXRayPressWork& Work)
	{
		TArray<FString> Parts;
		FString Short;
		if (!Work.PlayerInputMode.IsEmpty())
		{
			Short = ShortInputMode(Work.PlayerInputMode);
			Parts.Add(FString::Printf(TEXT("Player controller: %s."), *Short));
		}
		const FInputXRayUIRouterState& Router = Work.UIRouter;
		if (Router.bValid)
		{
			Short = Short.IsEmpty() ? Router.ActiveInputMode : Short + TEXT(" / ") + Router.ActiveInputMode;
			Parts.Add(FString::Printf(TEXT("Common UI: %s, mouse capture %s%s."),
				*Router.ActiveInputMode, *Router.MouseCaptureMode,
				Router.bPendingTreeChange ? TEXT(", tree rebuilding") : TEXT("")));
		}
		if (!Parts.IsEmpty())
		{
			AddStep(*Work.Press, TEXT("Input mode"), EInputXRayStepState::Info, true, Short, FString::Join(Parts, TEXT(" ")));
		}
	}

	static FString DescribeUIBinding(const FInputXRayUIActionBinding& Binding)
	{
		return Binding.WidgetDescription.IsEmpty()
			? FString::Printf(TEXT("'%s'"), *Binding.ActionName)
			: FString::Printf(TEXT("'%s' on %s"), *Binding.ActionName, *Binding.WidgetDescription);
	}

	/** Common UI's viewport client routes every key through the UI action router before the game. */
	static bool AnalyzeUIRouter(FInputXRayPressWork& Work, const TCHAR* Name)
	{
		FInputXRayPress& Press = *Work.Press;
		const FInputXRayUIRouterState& Router = Work.UIRouter;
		const FString KeyName = Press.Key.GetDisplayName().ToString();

		if (!Router.bValid)
		{
			FInputXRayStep& Step = AddStep(Press, Name, EInputXRayStepState::Blocked, false, TEXT("Kept by Common UI"), FString::Printf(
				TEXT("%s sends keys to Common UI's router first. The router used or blocked it. The Common UI add-on isn't enabled."),
				*Work.ViewportClientClass));
			Explain(Step, TEXT("Common UI kept it"),
				FString::Printf(TEXT("Your menu system (Common UI) kept %s before the game saw it."), *KeyName),
				TEXT("Enable the Input X-Ray: Common UI plugin to see exactly why."),
				{ TEXT("Enable the InputXRayCommonUI plugin.") });
			return false;
		}

		// The router tries hold bindings first, then press bindings, in the active input mode only.
		for (const FInputXRayUIActionBinding& Binding : Router.MatchingBindings)
		{
			if (Binding.bAllowedInActiveMode && Binding.bIsHold)
			{
				FInputXRayStep& Step = AddStep(Press, Name, EInputXRayStepState::Blocked, false, Binding.ActionName, FString::Printf(
					TEXT("Hold action %s (%.2f s) listens for this key. The router keeps it."), *DescribeUIBinding(Binding), Binding.HoldSeconds));
				Explain(Step, TEXT("A menu hold action kept it"),
					FString::Printf(TEXT("A menu action ('%s') is waiting for you to hold %s, so the game doesn't get it."), *Binding.ActionName, *KeyName),
					TEXT("Close that menu during play, or remove the hold action from it."),
					{ TEXT("Deactivate the widget while playing."), TEXT("Remove the hold binding.") });
				return false;
			}
		}
		for (const FInputXRayUIActionBinding& Binding : Router.MatchingBindings)
		{
			if (Binding.bAllowedInActiveMode && Binding.bListensForPress && Binding.bConsumesInput)
			{
				FInputXRayStep& Step = AddStep(Press, Name, EInputXRayStepState::Blocked, false, Binding.ActionName, FString::Printf(
					TEXT("UI action %s ran and consumes input."), *DescribeUIBinding(Binding)));
				Explain(Step, TEXT("A menu action used it"),
					FString::Printf(TEXT("A menu action ('%s') used %s, so the game didn't get it."), *Binding.ActionName, *KeyName),
					TEXT("Turn off Consume Input on that action, or close the menu during play."),
					{ TEXT("Close that menu while playing.") });
				return false;
			}
		}

		if (!Router.bCanProcessNormalGameInput)
		{
			FInputXRayStep& Step = AddStep(Press, Name, EInputXRayStepState::Blocked, true, FString::Printf(TEXT("%s mode"), *Router.ActiveInputMode), FString::Printf(
				TEXT("The router is in %s mode without viewport mouse capture. It blocks keys the UI doesn't use."), *Router.ActiveInputMode));
			Explain(Step, TEXT("A menu takes all input"),
				TEXT("A menu is open and set to take all input, so the game gets no keys."),
				TEXT("Make that menu's Get Desired Input Config return Game or All."),
				{ TEXT("Close the menu while playing.") });
			return false;
		}

		FInputXRayStep& Step = AddStep(Press, Name, EInputXRayStepState::Blocked, false, TEXT("Kept by Common UI"), FString::Printf(
			TEXT("Router was in %s mode with no consuming action for this key. Something else in %s kept it."),
			*Router.ActiveInputMode, *Work.ViewportClientClass));
		Explain(Step, TEXT("Common UI kept it"),
			FString::Printf(TEXT("Your menu system kept %s, but no menu action uses it."), *KeyName),
			TEXT("Look for custom code that catches keys before the game."),
			{ TEXT("Check menu actions on hidden or disabled widgets."), TEXT("Check controls set up for other players.") });
		return false;
	}

	/** True when an action mapped to this key produced any event: proof the key reached the game. */
	static bool AnyActionSawEvents(const FInputXRayPressWork& Work)
	{
		const TArray<FInputXRayMappingFate>& Fates = Work.Mappings.Fates;
		for (int32 Index = 0; Index < Fates.Num(); ++Index)
		{
			if (Fates[Index].bLive && Work.ActionSamples.IsValidIndex(Index) && Work.ActionSamples[Index].EventsSeen != 0)
			{
				return true;
			}
		}
		return false;
	}

	/** Step 5: UGameViewportClient::InputKey. Returns false when the key stopped here or is pending. */
	static bool AnalyzeViewportClient(FInputXRayPressWork& Work)
	{
		FInputXRayPress& Press = *Work.Press;
		const TCHAR* Name = TEXT("Game viewport client");
		const FString KeyName = Press.Key.GetDisplayName().ToString();

		if (Work.bViewportClientPassedOn)
		{
			AddStep(Press, Name, EInputXRayStepState::Passed, true, Work.UIRouter.bValid ? TEXT("Let through") : TEXT("Passed on"),
				FString::Printf(TEXT("%s passed it on (OnInputKey fired)."), *Work.ViewportClientClass));
			return true;
		}

		// The controller or an action got the key, so this step let it through,
		// even if its pass-on signal wasn't matched to this press.
		if (Work.bPlayerInputSaw || AnyActionSawEvents(Work))
		{
			AddStep(Press, Name, EInputXRayStepState::Passed, false, Work.UIRouter.bValid ? TEXT("Let through") : TEXT("Passed on"),
				FString::Printf(TEXT("%s passed it on: the player controller got the key."), *Work.ViewportClientClass));
			return true;
		}

		// Our first look runs before the key reaches the viewport client. Don't judge it yet.
		if (Press.bOpen && Work.TicksSincePress < 2)
		{
			AddStep(Press, Name, EInputXRayStepState::Pending, true, TEXT("Waiting"), TEXT("Waiting for the next frame."));
			return false;
		}

		if (Work.bViewportIgnoredInput)
		{
			FInputXRayStep& Step = AddStep(Press, Name, EInputXRayStepState::Blocked, true, TEXT("Ignoring input"), FString::Printf(
				TEXT("%s::IgnoreInput() was true.%s"), *Work.ViewportClientClass,
				Work.PlayerInputMode.IsEmpty() ? TEXT("") : *FString::Printf(TEXT(" Input mode: %s."), *ShortInputMode(Work.PlayerInputMode))));
			Explain(Step, TEXT("Input mode is UI Only"),
				TEXT("Your game is set to send keys only to the UI, so the player can't get them."),
				TEXT("Call Set Input Mode Game Only (or Game And UI) when gameplay starts."),
				{ TEXT("Call Set Input Mode Game Only after closing the menu."), TEXT("Use Game And UI if both need keys.") });
			return false;
		}

		if (Press.Key == EKeys::Enter && Work.Modifiers.Contains(TEXT("Alt")))
		{
			FInputXRayStep& Step = AddStep(Press, Name, EInputXRayStepState::Blocked, false, TEXT("Fullscreen toggle"),
				TEXT("Alt+Enter toggles fullscreen and isn't passed on."));
			Explain(Step, TEXT("Fullscreen shortcut"),
				TEXT("Alt+Enter switches fullscreen, so the game doesn't get it."),
				TEXT("Use another key, or turn off Alt Enter Toggles Fullscreen in Project Settings > Input."));
			return false;
		}

		if (Work.bViewportClientIsCommonUI)
		{
			return AnalyzeUIRouter(Work, Name);
		}

		FInputXRayStep& Step = AddStep(Press, Name, EInputXRayStepState::Blocked, false, TEXT("Kept it"), FString::Printf(
			TEXT("%s got the key but didn't pass it on (OnInputKey never fired)."), *Work.ViewportClientClass));
		Explain(Step, TEXT("Custom code kept it"),
			FString::Printf(TEXT("Custom code in your project kept %s before the game got it."), *KeyName),
			FString::Printf(TEXT("Look for custom key handling in %s."), *Work.ViewportClientClass));
		return false;
	}

	/** Step 6: the player controller's PlayerInput. Returns false when the key stopped here or is pending. */
	static bool AnalyzePlayerInput(FInputXRayPressWork& Work)
	{
		FInputXRayPress& Press = *Work.Press;
		const TCHAR* Name = TEXT("Player input");
		const FString KeyName = Press.Key.GetDisplayName().ToString();

		if (Work.bPlayerInputSaw)
		{
			AddStep(Press, Name, EInputXRayStepState::Passed, true, Work.PlayerControllerName, FString::Printf(
				TEXT("%s registered the press."), *Work.PlayerControllerName));
			return true;
		}
		if (AnyActionSawEvents(Work))
		{
			AddStep(Press, Name, EInputXRayStepState::Passed, false, Work.PlayerControllerName, FString::Printf(
				TEXT("An action mapped to this key ran, so %s got the press."), *Work.PlayerControllerName));
			return true;
		}
		if (!Work.bHasLocalPlayer)
		{
			FInputXRayStep& Step = AddStep(Press, Name, EInputXRayStepState::Blocked, true, TEXT("No player"),
				TEXT("No local player owns this input device."));
			Explain(Step, TEXT("No player for this device"),
				TEXT("No player is using this keyboard or controller."),
				TEXT("Make sure a player is spawned for this device."));
			return false;
		}
		if (!Work.bHasPlayerController)
		{
			FInputXRayStep& Step = AddStep(Press, Name, EInputXRayStepState::Blocked, true, TEXT("No controller"),
				TEXT("The local player has no player controller yet."));
			Explain(Step, TEXT("No player controller"),
				TEXT("There's no player controller yet, so nothing can receive keys."),
				TEXT("Check Player Controller Class in your Game Mode."));
			return false;
		}
		if (Work.TicksSincePress < 2 && Press.bOpen)
		{
			AddStep(Press, Name, EInputXRayStepState::Pending, true, TEXT("Waiting"), TEXT("Waiting for the next frame."));
			return false;
		}
		if (Work.bConsoleOpen)
		{
			FInputXRayStep& Step = AddStep(Press, Name, EInputXRayStepState::Blocked, true, TEXT("Console open"),
				TEXT("The in-game console was open and took the key."));
			Explain(Step, TEXT("Console was open"),
				TEXT("The console was open, so it took the key."),
				TEXT("Close the console (press the ` key) and try again."));
			return false;
		}
		FInputXRayStep& Step = AddStep(Press, Name, EInputXRayStepState::Blocked, false, Work.PlayerControllerName, FString::Printf(
			TEXT("The viewport passed it on, but %s's PlayerInput never registered it."), *Work.PlayerControllerName));
		Explain(Step, TEXT("Controller never got it"),
			FString::Printf(TEXT("Your player controller never received %s."), *KeyName),
			FString::Printf(TEXT("Look for code in %s that changes how keys are handled."), *Work.PlayerControllerName),
			{ TEXT("Look for code that catches keys before the controller.") });
		return false;
	}

	static FString DescribeContexts(const FInputXRayMappingSnapshot& Snapshot)
	{
		TArray<FString> Parts;
		for (const FInputXRayContextInfo& Context : Snapshot.Contexts)
		{
			Parts.Add(FString::Printf(TEXT("%s (%d)"), *Context.Name, Context.Priority));
		}
		return FString::Join(Parts, TEXT(", "));
	}

	/** Step 7: active mapping contexts, priority and consume order. */
	static bool AnalyzeMappingContexts(FInputXRayPressWork& Work)
	{
		FInputXRayPress& Press = *Work.Press;
		const FInputXRayMappingSnapshot& Snapshot = Work.Mappings;
		const TCHAR* Name = TEXT("Mapping contexts");
		const FString KeyName = Press.Key.GetDisplayName().ToString();

		if (!Snapshot.bTaken)
		{
			AddStep(Press, Name, EInputXRayStepState::Pending, true, TEXT("Waiting"), TEXT("Waiting for a player controller."));
			return false;
		}
		if (!Snapshot.Problem.IsEmpty())
		{
			FInputXRayStep& Step = AddStep(Press, Name, EInputXRayStepState::Blocked, true, TEXT("Not running"), Snapshot.Problem);
			if (Snapshot.PlayerInputClass.IsEmpty())
			{
				Explain(Step, TEXT("Player not ready"),
					TEXT("The player isn't ready to read controls yet."),
					TEXT("Press the key again once the player has spawned."));
			}
			else if (Snapshot.Problem.StartsWith(TEXT("Couldn't")))
			{
				Explain(Step, TEXT("Couldn't read controls"),
					TEXT("Input X-Ray couldn't read your controls in this engine version."),
					TEXT("Check the details below, or report this to Input X-Ray."));
			}
			else
			{
				Explain(Step, TEXT("Enhanced Input is off"),
					TEXT("Your project isn't using Enhanced Input for this player."),
					TEXT("Set Default Player Input Class to EnhancedPlayerInput in Project Settings > Input."),
					{ TEXT("Set Default Player Input Class to EnhancedPlayerInput."), TEXT("Set Default Input Component Class to EnhancedInputComponent.") });
			}
			return false;
		}
		if (Snapshot.Contexts.IsEmpty())
		{
			FInputXRayStep& Step = AddStep(Press, Name, EInputXRayStepState::Blocked, true, TEXT("None added"), FString::Printf(
				TEXT("No mapping contexts are added for %s."), *Work.PlayerControllerName));
			Explain(Step, TEXT("No controls set up"),
				TEXT("Your game hasn't turned on any controls yet, so no key does anything."),
				TEXT("Call Add Mapping Context in BeginPlay of your character or controller."),
				{ TEXT("Call Add Mapping Context on the Enhanced Input Local Player Subsystem."), TEXT("Do it in BeginPlay or when the pawn is possessed.") });
			return false;
		}
		if (Snapshot.Fates.IsEmpty())
		{
			FString Text = FString::Printf(TEXT("No added context maps %s. Added: %s."), *KeyName, *DescribeContexts(Snapshot));
			FString Fix = FString::Printf(TEXT("Add %s to an action in your mapping context."), *KeyName);
			if (Snapshot.UnaddedContextsWithKey.Num())
			{
				Text += FString::Printf(TEXT(" Never added: %s."), *FString::Join(Snapshot.UnaddedContextsWithKey, TEXT(", ")));
				Fix = FString::Printf(TEXT("%s uses this key but is never added. Add it with Add Mapping Context."), *Snapshot.UnaddedContextsWithKey[0]);
			}
			FInputXRayStep& Step = AddStep(Press, Name, EInputXRayStepState::Blocked, true, TEXT("Key not mapped"), MoveTemp(Text));
			Explain(Step, TEXT("Key isn't mapped"),
				FString::Printf(TEXT("Nothing in your game is set up to listen for %s."), *KeyName),
				MoveTemp(Fix),
				{ FString::Printf(TEXT("Map %s to an action in an added context."), *KeyName), TEXT("Add the context that maps it.") },
				Snapshot.Contexts[0].Context.Get());
			return false;
		}

		TArray<FString> Live;
		TArray<FString> NotLive;
		const FInputXRayMappingFate* FirstProblem = nullptr;
		for (const FInputXRayMappingFate& Fate : Snapshot.Fates)
		{
			if (Fate.bLive)
			{
				Live.Add(FString::Printf(TEXT("%s in %s"), *Fate.ActionName, *Fate.ContextName));
			}
			else
			{
				NotLive.Add(FString::Printf(TEXT("%s: %s"), *Fate.ActionName, *Fate.Problem));
				FirstProblem = FirstProblem ? FirstProblem : &Fate;
			}
		}

		if (Live.IsEmpty())
		{
			const FInputXRayMappingFate& Fate = *FirstProblem;
			const FString Action = FriendlyAction(Fate.ActionName);
			FInputXRayStep& Step = AddStep(Press, Name, EInputXRayStepState::Blocked, Fate.bProblemProven,
				Fate.HiddenByContext.IsEmpty() ? Fate.ContextName : Fate.HiddenByContext,
				FString::Join(NotLive, TEXT(" ")));
			switch (Fate.ProblemKind)
			{
			case EInputXRayMappingProblem::HiddenByHigherPriority:
				Explain(Step, TEXT("Another control took the key"),
					FString::Printf(TEXT("Another control in %s also uses %s and wins, so %s never gets it."), *Fate.HiddenByContext, *KeyName, *Action),
					FString(TEXT("Use a different key for one of them, or untick Consume Input on the other action.")),
					{ TEXT("Bind one of the two actions to another key."), TEXT("Untick Consume Lower Priority Enhanced Input Mappings on the other action."), TEXT("Give the contexts different priorities.") },
					Fate.HiddenByContextAsset.Get());
				break;
			case EInputXRayMappingProblem::FilteredByInputMode:
				Explain(Step, TEXT("Switched off in this mode"),
					FString::Printf(TEXT("The controls in %s are switched off in the game's current mode."), *Fate.ContextName),
					FString::Printf(TEXT("Check the Input Mode settings on %s."), *Fate.ContextName),
					{ TEXT("Change the context's input mode query."), TEXT("Change the player's current input mode.") },
					Fate.Context.Get());
				break;
			case EInputXRayMappingProblem::WrongKeyProfile:
			case EInputXRayMappingProblem::Remapped:
				Explain(Step, TEXT("Key was rebound"),
					FString::Printf(TEXT("The player's key settings moved %s to a different key."), *Action),
					TEXT("Check or reset the player's key bindings."),
					{ TEXT("Reset the player's key profile."), TEXT("Press the key the action is bound to now.") },
					Fate.Context.Get());
				break;
			default:
				Explain(Step, TEXT("Controls just changed"),
					FString::Printf(TEXT("%s was only just turned on and wasn't ready yet."), *Fate.ContextName),
					TEXT("Press the key again."),
					{ TEXT("If this keeps happening, look for code that removes the context.") },
					Fate.Context.Get());
				break;
			}
			return false;
		}

		FString Text = FString::Printf(TEXT("Live: %s."), *FString::Join(Live, TEXT(", ")));
		if (NotLive.Num())
		{
			Text += FString::Printf(TEXT(" Not live: %s"), *FString::Join(NotLive, TEXT(" ")));
		}
		AddStep(Press, Name, EInputXRayStepState::Passed, true, FString::Printf(TEXT("%d active"), Snapshot.Contexts.Num()), MoveTemp(Text));
		return true;
	}

	/** Why a live mapping's action never reached Triggered: technical and plain versions. */
	struct FNoTrigger
	{
		FString Text;
		FString Reason;
		FString Plain;
		FString PlainFix;
		TArray<FString> Fixes;
		bool bProven = true;
		bool bOnContext = false;
	};

	static FNoTrigger ExplainNoTrigger(const FInputXRayPress& Press, const FInputXRayMappingFate& Fate, const FInputXRayActionSample& Sample)
	{
		const double Held = Press.GetHeldSeconds(FPlatformTime::Seconds());
		const FString KeyName = Press.Key.GetDisplayName().ToString();
		const FString Action = FriendlyAction(Fate.ActionName);
		FNoTrigger Out;

		if (Fate.bIgnoredUntilRelease)
		{
			Out.Text = FString::Printf(TEXT("%s was down when mappings were rebuilt. Ignored until released."), *KeyName);
			Out.Reason = TEXT("Held while controls changed");
			Out.Plain = FString::Printf(TEXT("%s was already held when the controls changed, so this press was skipped."), *KeyName);
			Out.PlainFix = TEXT("Let go of the key and press it again.");
			return Out;
		}
		if (Sample.bPausedWhileHeld && !Fate.bTriggerWhenPaused)
		{
			Out.Text = FString::Printf(TEXT("Game paused. %s has Trigger When Paused off."), *Fate.ActionName);
			Out.Reason = TEXT("Game was paused");
			Out.Plain = FString::Printf(TEXT("The game was paused, and %s is set not to work while paused."), *Action);
			Out.PlainFix = FString::Printf(TEXT("Tick Trigger When Paused on %s."), *Fate.ActionName);
			Out.Fixes = { TEXT("Tick Trigger When Paused on the action."), TEXT("Unpause before pressing the key.") };
			return Out;
		}
		if (Fate.ChordActions.Num() && !Sample.bChordSeenTriggered)
		{
			TArray<FString> Names;
			for (const TWeakObjectPtr<const UInputAction>& Chord : Fate.ChordActions)
			{
				Names.Add(FriendlyAction(GetNameSafe(Chord.Get())));
			}
			const FString Joined = FString::Join(Names, TEXT(" and "));
			Out.Text = FString::Printf(TEXT("Chorded with %s, which was never active."), *Joined);
			Out.Reason = TEXT("Needs another key too");
			Out.Plain = FString::Printf(TEXT("%s only works while %s is also held."), *Action, *Joined);
			Out.PlainFix = FString::Printf(TEXT("Hold %s as well, or remove the Chord trigger from %s."), *Joined, *Action);
			Out.Fixes = { TEXT("Hold the chord key too."), TEXT("Remove the Chorded Action trigger.") };
			return Out;
		}
		if (Fate.HoldThreshold >= 0.f && Held < Fate.HoldThreshold)
		{
			Out.Text = FString::Printf(TEXT("Hold needs %.2f s. Held %.2f s (Enhanced Input counted %.2f s). %s."),
				Fate.HoldThreshold, Held, Sample.MaxElapsedSeconds,
				(Sample.EventsSeen & static_cast<uint8>(8)) ? TEXT("Canceled") : TEXT("Never completed"));
			Out.Reason = TEXT("Not held long enough");
			Out.Plain = FString::Printf(TEXT("%s needs you to hold %s for %.1f s, but you only held it %.1f s."), *Action, *KeyName, Fate.HoldThreshold, Held);
			Out.PlainFix = FString::Printf(TEXT("Hold the key longer, or lower Hold Time Threshold on %s."), *Action);
			Out.Fixes = { TEXT("Hold the key longer."), TEXT("Lower Hold Time Threshold."), TEXT("Use a Pressed trigger instead of Hold.") };
			return Out;
		}
		if (Fate.TapThreshold >= 0.f && Held > Fate.TapThreshold)
		{
			Out.Text = FString::Printf(TEXT("Tap needs release within %.2f s. Held %.2f s."), Fate.TapThreshold, Held);
			Out.Reason = TEXT("Held too long for a tap");
			Out.Plain = FString::Printf(TEXT("%s needs a quick tap (under %.1f s), but you held %s for %.1f s."), *Action, Fate.TapThreshold, *KeyName, Held);
			Out.PlainFix = FString::Printf(TEXT("Tap faster, or raise Tap Release Time Threshold on %s."), *Action);
			Out.Fixes = { TEXT("Tap the key quickly."), TEXT("Raise Tap Release Time Threshold.") };
			return Out;
		}

		Out.bProven = false;
		Out.bOnContext = true;
		if (Sample.EventsSeen == 0)
		{
			Out.Text = FString::Printf(TEXT("%s never started. Modifiers or actuation threshold may zero the value."), *Fate.ActionName);
			Out.Reason = TEXT("Action never started");
			Out.Plain = FString::Printf(TEXT("%s reached %s, but its settings turned the press into nothing."), *KeyName, *Action);
			Out.PlainFix = FString::Printf(TEXT("Check the modifiers and triggers on %s in %s."), *Action, *Fate.ContextName);
			Out.Fixes = { TEXT("Check modifiers: dead zone, negate, scale."), TEXT("Check the triggers' actuation threshold.") };
			return Out;
		}
		Out.Text = FString::Printf(TEXT("%s reported %s, never Triggered. Triggers: %s."),
			*Fate.ActionName, *FInputXRayActionTrace::DescribeEvents(Sample.EventsSeen), *Fate.TriggerSummary);
		Out.Reason = TEXT("Started, never finished");
		Out.Plain = FString::Printf(TEXT("%s started but never finished triggering."), *Action);
		Out.PlainFix = FString::Printf(TEXT("Check the triggers on %s (%s)."), *Action, *Fate.TriggerSummary);
		Out.Fixes = { TEXT("Check each trigger's settings."), TEXT("Try a single Pressed trigger to test.") };
		return Out;
	}

	/** Step 8: did any live action reach Triggered, and if not, why. */
	static bool AnalyzeTriggers(FInputXRayPressWork& Work)
	{
		FInputXRayPress& Press = *Work.Press;
		const TCHAR* Name = TEXT("Action triggers");
		const TArray<FInputXRayMappingFate>& Fates = Work.Mappings.Fates;

		TArray<FString> Fired;
		TArray<FString> FiredShort;
		for (int32 Index = 0; Index < Fates.Num(); ++Index)
		{
			if (Fates[Index].bLive && (Work.ActionSamples[Index].EventsSeen & static_cast<uint8>(1)))
			{
				Fired.Add(FString::Printf(TEXT("%s (%s)"), *Fates[Index].ActionName, *FInputXRayActionTrace::DescribeEvents(Work.ActionSamples[Index].EventsSeen)));
				FiredShort.Add(Fates[Index].ActionName);
			}
		}
		if (Fired.Num())
		{
			Press.bFired = true;
			AddStep(Press, Name, EInputXRayStepState::Passed, true, FString::Join(FiredShort, TEXT(", ")),
				FString::Printf(TEXT("Fired: %s."), *FString::Join(Fired, TEXT(", "))));
			return true;
		}

		// Released triggers and hold-and-release fire on the way up, so keep waiting while the key is held.
		if (Press.bOpen)
		{
			TArray<FString> Progress;
			for (int32 Index = 0; Index < Fates.Num(); ++Index)
			{
				if (Fates[Index].bLive)
				{
					const FInputXRayActionSample& Sample = Work.ActionSamples[Index];
					Progress.Add(FString::Printf(TEXT("%s: %s"), *Fates[Index].ActionName, *FInputXRayActionTrace::DescribeEvents(Sample.EventsSeen)));
				}
			}
			AddStep(Press, Name, EInputXRayStepState::Pending, true, TEXT("Watching"), FString::Printf(TEXT("Watching. %s"), *FString::Join(Progress, TEXT("; "))));
			return false;
		}

		TArray<FString> Texts;
		const FInputXRayMappingFate* FirstFate = nullptr;
		FNoTrigger First;
		bool bAllProven = true;
		for (int32 Index = 0; Index < Fates.Num(); ++Index)
		{
			if (Fates[Index].bLive)
			{
				FNoTrigger Why = ExplainNoTrigger(Press, Fates[Index], Work.ActionSamples[Index]);
				Texts.Add(Why.Text);
				bAllProven &= Why.bProven;
				if (!FirstFate)
				{
					FirstFate = &Fates[Index];
					First = MoveTemp(Why);
				}
			}
		}
		FInputXRayStep& Step = AddStep(Press, Name, EInputXRayStepState::Blocked, bAllProven,
			FirstFate ? FirstFate->ActionName : FString(), FString::Join(Texts, TEXT(" ")));
		const UObject* Asset = FirstFate ? (First.bOnContext ? static_cast<const UObject*>(FirstFate->Context.Get()) : static_cast<const UObject*>(FirstFate->Action.Get())) : nullptr;
		Explain(Step, First.Reason, First.Plain, First.PlainFix, First.Fixes, Asset);
		return false;
	}

	/** Step 9: does anything listen for the events the action produced? */
	static void AnalyzeBindings(FInputXRayPressWork& Work)
	{
		FInputXRayPress& Press = *Work.Press;
		const TCHAR* Name = TEXT("Bindings");

		if (!Work.bBindingsChecked)
		{
			AddStep(Press, Name, EInputXRayStepState::Pending, false, TEXT("On release"), TEXT("Checked when the key is released."));
			return;
		}

		TArray<FString> Unheard;
		TArray<FString> Heard;
		FString FirstUnheard;
		const TArray<FInputXRayMappingFate>& Fates = Work.Mappings.Fates;
		for (int32 Index = 0; Index < Fates.Num(); ++Index)
		{
			if (!Fates[Index].bLive || Work.ActionSamples[Index].EventsSeen == 0 || !Work.BindingNotes.IsValidIndex(Index))
			{
				continue;
			}
			if (Work.BindingListens[Index])
			{
				Heard.Add(Work.BindingNotes[Index]);
			}
			else
			{
				FirstUnheard = FirstUnheard.IsEmpty() ? Fates[Index].ActionName : FirstUnheard;
				Unheard.Add(FString::Printf(TEXT("%s: nothing listens for %s. %s"),
					*Fates[Index].ActionName, *FInputXRayActionTrace::DescribeEvents(Work.ActionSamples[Index].EventsSeen), *Work.BindingNotes[Index]));
			}
		}

		if (Unheard.Num())
		{
			const FString Action = FriendlyAction(FirstUnheard);
			FInputXRayStep& Step = AddStep(Press, Name, EInputXRayStepState::Blocked, false, TEXT("Nobody listens"), FString::Join(Unheard, TEXT(" ")));
			Explain(Step, TEXT("Nothing uses the action"),
				FString::Printf(TEXT("%s fired, but nothing in your game does anything when it does."), *Action),
				FString::Printf(TEXT("Add an %s event to your character or player controller Blueprint."), *FirstUnheard),
				{ FString::Printf(TEXT("Add an Enhanced Input Action %s event."), *FirstUnheard), TEXT("Make sure the Blueprint with the event is possessed, or has input enabled.") });
		}
		else
		{
			AddStep(Press, Name, EInputXRayStepState::Passed, false, Heard.Num() ? TEXT("Bound") : TEXT("Nothing to send"),
				Heard.Num() ? FString::Join(Heard, TEXT(" ")) : FString(TEXT("No action events to deliver.")));
		}
	}

	/** Copies the per-action evidence into the press, for the UI. */
	static void FillActionTraces(FInputXRayPressWork& Work)
	{
		FInputXRayPress& Press = *Work.Press;
		Press.Actions.Reset();
		const TArray<FInputXRayMappingFate>& Fates = Work.Mappings.Fates;
		for (int32 Index = 0; Index < Fates.Num(); ++Index)
		{
			const FInputXRayMappingFate& Fate = Fates[Index];
			const FInputXRayActionSample& Sample = Work.ActionSamples[Index];

			FInputXRayActionTrace& Trace = Press.Actions.AddDefaulted_GetRef();
			Trace.ActionName = Fate.ActionName;
			Trace.ActionAsset = FSoftObjectPath(Fate.Action.Get());
			Trace.ContextName = Fate.ContextName;
			Trace.ContextAsset = FSoftObjectPath(Fate.Context.Get());
			Trace.ContextPriority = Fate.ContextPriority;
			Trace.TriggerSummary = Fate.TriggerSummary;
			Trace.bMappingLive = Fate.bLive;
			Trace.MappingProblem = Fate.bIgnoredUntilRelease
				? FString(TEXT("Live, but ignored until the key is released."))
				: Fate.Problem;
			Trace.EventsSeen = Sample.EventsSeen;
			Trace.MaxElapsedSeconds = Sample.MaxElapsedSeconds;
			Trace.TriggerNotes = Fate.TriggerNotes;
			if (Fate.bLive && !Press.bOpen && !(Sample.EventsSeen & static_cast<uint8>(1)))
			{
				Trace.TriggerProblem = ExplainNoTrigger(Press, Fate, Sample).Text;
			}
			if (Work.BindingNotes.IsValidIndex(Index))
			{
				Trace.BindingNote = Work.BindingNotes[Index];
				Trace.bHasBindingForSeenEvents = Work.BindingListens[Index];
			}
		}
	}

	/** Display-only state for the details view. */
	static void FillDisplayState(FInputXRayPressWork& Work)
	{
		FInputXRayPress& Press = *Work.Press;
		Press.PlayerControllerName = Work.PlayerControllerName;
		Press.PawnName = Work.PawnName;
		Press.bInputEnabled = Work.bInputEnabled;
		Press.PlayerInputMode = ShortInputMode(Work.PlayerInputMode);
		Press.bCommonUI = Work.bViewportClientIsCommonUI;
		Press.CommonUIMode = Work.UIRouter.bValid ? Work.UIRouter.ActiveInputMode : FString();
		Press.CommonUIMouseCapture = Work.UIRouter.bValid ? Work.UIRouter.MouseCaptureMode : FString();

		// The context where the key stopped, when the mapping step blocked it.
		FString BlockingContext;
		bool bMappingBlocked = false;
		for (const FInputXRayStep& Step : Press.Steps)
		{
			if (Step.Name == TEXT("Mapping contexts") && Step.State == EInputXRayStepState::Blocked)
			{
				bMappingBlocked = true;
			}
		}
		if (bMappingBlocked)
		{
			for (const FInputXRayMappingFate& Fate : Work.Mappings.Fates)
			{
				if (!Fate.bLive)
				{
					BlockingContext = Fate.HiddenByContext.IsEmpty() ? Fate.ContextName : Fate.HiddenByContext;
					break;
				}
			}
		}

		Press.Contexts.Reset();
		for (const FInputXRayContextInfo& Context : Work.Mappings.Contexts)
		{
			FInputXRayContextRow& Row = Press.Contexts.AddDefaulted_GetRef();
			Row.Name = Context.Name;
			Row.Asset = FSoftObjectPath(Context.Context.Get());
			Row.Priority = Context.Priority;
			Row.bMapsKey = Context.bMapsKey;
			Row.bFilteredByInputMode = Context.bFilteredByInputMode;
			Row.bBlocking = !BlockingContext.IsEmpty() && Context.Name == BlockingContext;
		}

		// The action this press is about: the first that fired, else the first live, else the first mapped.
		const FInputXRayActionTrace* Main = nullptr;
		for (const FInputXRayActionTrace& Action : Press.Actions)
		{
			if (Action.EventsSeen & static_cast<uint8>(1)) { Main = &Action; break; }
		}
		for (const FInputXRayActionTrace& Action : Press.Actions)
		{
			if (!Main && Action.bMappingLive) { Main = &Action; }
		}
		if (!Main && Press.Actions.Num())
		{
			Main = &Press.Actions[0];
		}
		Press.ActionLabel = Main ? FriendlyAction(Main->ActionName) : FString();
	}

	void AnalyzePress(FInputXRayPressWork& Work, const FInputXRayClientContext& Client)
	{
		FInputXRayPress& Press = *Work.Press;
		Press.Steps.Reset();
		const FString KeyName = Press.Key.GetDisplayName().ToString();

		// Step 1: raw input, as our own preprocessor saw it.
		const FString KeyWithModifiers = Work.Modifiers.IsEmpty() ? KeyName : Work.Modifiers + TEXT("+") + KeyName;
		AddStep(Press, TEXT("Raw input"), EInputXRayStepState::Passed, true, KeyWithModifiers, FString::Printf(
			TEXT("Received %s (user %u, frame %llu)."), *KeyWithModifiers, Press.UserIndex, Work.PressFrame));

		// Step 2: was it heading for a game window?
		bool bReached = true;
		{
			const TCHAR* Name = Work.bIsMouse ? TEXT("Cursor") : TEXT("Keyboard focus");
			if (Work.bClientHasFocus)
			{
				AddStep(Press, Name, EInputXRayStepState::Passed, true, TEXT("Game window"), Work.bIsMouse
					? FString::Printf(TEXT("The cursor was over %s."), *GameWindow(Client))
					: FString::Printf(TEXT("Focus was in %s (%s)."), *GameWindow(Client), *Work.FocusedWidget));
			}
			else
			{
				FInputXRayStep& Step = AddStep(Press, Name, EInputXRayStepState::Blocked, true, TEXT("Editor"), FString::Printf(
					TEXT("No game window had focus. Focus was on %s."), *Work.FocusedWidget));
				Explain(Step, TEXT("Game window not selected"),
					TEXT("The game window wasn't selected, so the key went to the editor."),
					TEXT("Click inside the game window, then press the key again."),
					{ TEXT("Click inside the game viewport first.") });
				bReached = false;
			}
		}

		// Each later step runs only if the key got through every step before it.
		if (bReached) { bReached = AnalyzePreprocessors(Work); }
		else          { AddNotReached(Press, TEXT("Input preprocessors")); }

		if (bReached) { bReached = AnalyzeWidgets(Work, Client) == ESlateOutcome::ReachedViewport; }
		else          { AddNotReached(Press, TEXT("Slate widgets")); }

		if (bReached) { AddInputModeStep(Work); }

		if (bReached) { bReached = AnalyzeViewportClient(Work); }
		else          { AddNotReached(Press, TEXT("Game viewport client")); }

		if (bReached) { bReached = AnalyzePlayerInput(Work); }
		else          { AddNotReached(Press, TEXT("Player input")); }

		if (bReached) { bReached = AnalyzeMappingContexts(Work); }
		else          { AddNotReached(Press, TEXT("Mapping contexts")); }

		Press.bFired = false;
		if (bReached) { bReached = AnalyzeTriggers(Work); }
		else          { AddNotReached(Press, TEXT("Action triggers")); }

		if (bReached) { AnalyzeBindings(Work); }
		else          { AddNotReached(Press, TEXT("Bindings")); }

		FillActionTraces(Work);
		FillDisplayState(Work);

		// Headline, in plain words: the first step that blocked, otherwise how far it got.
		Press.Verdict.Reset();
		bool bPending = false;
		for (const FInputXRayStep& Step : Press.Steps)
		{
			if (Step.State == EInputXRayStepState::Blocked && Press.Verdict.IsEmpty())
			{
				Press.Verdict = Step.Plain;
			}
			bPending |= Step.State == EInputXRayStepState::Pending;
		}
		if (Press.Verdict.IsEmpty())
		{
			if (Press.bFired)
			{
				Press.Verdict = FString::Printf(TEXT("%s worked."), *Press.ActionLabel);
			}
			else
			{
				Press.Verdict = bPending ? FString(TEXT("Watching the key...")) : FString(TEXT("The key reached your controls."));
			}
		}
	}
}
