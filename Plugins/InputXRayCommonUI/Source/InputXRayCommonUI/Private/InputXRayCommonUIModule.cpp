// Copyright (c) Input X-Ray contributors. MIT License, see LICENSE.

#include "CommonInputModeTypes.h"
#include "CommonUITypes.h"
#include "Blueprint/UserWidget.h"
#include "Components/Widget.h"
#include "Engine/LocalPlayer.h"
#include "Features/IModularFeatures.h"
#include "Input/CommonUIActionRouterBase.h"
#include "Input/CommonUIInputSettings.h"
#include "Input/UIActionBinding.h"
#include "InputAction.h"
#include "InputXRayUIRouterProbe.h"
#include "Modules/ModuleManager.h"

namespace InputXRayCommonUI
{
	static FString DescribeMouseCapture(EMouseCaptureMode Mode)
	{
		switch (Mode)
		{
		case EMouseCaptureMode::NoCapture: return TEXT("none");
		case EMouseCaptureMode::CapturePermanently: return TEXT("permanent");
		case EMouseCaptureMode::CapturePermanently_IncludingInitialMouseDown: return TEXT("permanent, including the first click");
		case EMouseCaptureMode::CaptureDuringMouseDown: return TEXT("while a button is down");
		case EMouseCaptureMode::CaptureDuringRightMouseDown: return TEXT("while the right button is down");
		default: return TEXT("unknown");
		}
	}

	/** "WBP_PauseMenu" for a user widget, "'ResumeButton' in WBP_PauseMenu" for a widget inside one. */
	static FString DescribeBoundWidget(const UWidget* Widget)
	{
		if (!Widget)
		{
			return FString();
		}
		const UUserWidget* Owner = Cast<UUserWidget>(Widget);
		if (!Owner)
		{
			Owner = Widget->GetTypedOuter<UUserWidget>();
		}
		FString ClassName = (Owner ? Owner->GetClass() : Widget->GetClass())->GetName();
		ClassName.RemoveFromEnd(TEXT("_C"));
		return (Owner && Owner != Widget) ? FString::Printf(TEXT("'%s' in %s"), *Widget->GetName(), *ClassName) : ClassName;
	}

	/** Reads UCommonUIActionRouterBase the way UCommonUIActionRouterBase::ProcessInput would use it. Read only. */
	class FCommonUIRouterProbe : public IInputXRayUIRouterProbe
	{
	public:
		virtual bool ProbeRouter(const ULocalPlayer& LocalPlayer, const FKey& Key, TConstArrayView<const UInputAction*> MappedActions, FInputXRayUIRouterState& OutState) const override
		{
			const UCommonUIActionRouterBase* Router = ULocalPlayer::GetSubsystem<UCommonUIActionRouterBase>(&LocalPlayer);
			if (!Router)
			{
				return false;
			}

			const ECommonInputMode ActiveMode = Router->GetActiveInputMode();
			OutState.RouterName = TEXT("Common UI's action router");
			OutState.ActiveInputMode = LexToString(ActiveMode);
			OutState.MouseCaptureMode = DescribeMouseCapture(Router->GetActiveMouseCaptureMode());
			OutState.bCanProcessNormalGameInput = Router->CanProcessNormalGameInput();
			OutState.bPendingTreeChange = Router->IsPendingTreeChange();

			const int32 UserIndex = LocalPlayer.GetLocalPlayerIndex();
			const bool bEnhancedInputSupport = CommonUI::IsEnhancedInputSupportEnabled();

			for (const FUIActionBindingHandle& Handle : Router->GatherActiveBindings())
			{
				const TSharedPtr<FUIActionBinding> Binding = FUIActionBinding::FindBinding(Handle);
				if (!Binding.IsValid() || Binding->UserIndex != UserIndex)
				{
					continue;
				}

				bool bMatches = false;
				bool bIsHold = false;
				bool bViaInputAction = false;
				float HoldSeconds = 0.f;

				for (const FUIActionKeyMapping& Mapping : Binding->HoldMappings)
				{
					if (Mapping.Key == Key)
					{
						bMatches = bIsHold = true;
						HoldSeconds = Mapping.HoldTime;
						break;
					}
				}
				if (!bMatches)
				{
					for (const FUIActionKeyMapping& Mapping : Binding->NormalMappings)
					{
						if (Mapping.Key == Key)
						{
							bMatches = true;
							break;
						}
					}
				}
				const UInputAction* InputAction = Binding->InputAction.Get();
				if (!bMatches && bEnhancedInputSupport && InputAction)
				{
					// The router asks Common UI for the action's keys; do the same.
					TArray<FKey> ActionKeys;
					CommonUI::GetEnhancedInputActionKeys(&LocalPlayer, InputAction, ActionKeys);
					bMatches = bViaInputAction = ActionKeys.Contains(Key);
				}
				if (!bMatches)
				{
					continue;
				}

				FInputXRayUIActionBinding& Out = OutState.MatchingBindings.AddDefaulted_GetRef();
				Out.ActionName = !Binding->ActionDisplayName.IsEmpty() ? Binding->ActionDisplayName.ToString()
					: (InputAction ? InputAction->GetName() : Binding->ActionName.ToString());
				Out.WidgetDescription = DescribeBoundWidget(Binding->BoundWidget.Get());
				Out.InputModeName = LexToString(Binding->InputMode);
				Out.bAllowedInActiveMode = ActiveMode == ECommonInputMode::All || ActiveMode == Binding->InputMode;
				Out.bConsumesInput = Binding->bConsumesInput;
				Out.bIsHold = bIsHold;
				Out.HoldSeconds = HoldSeconds;
				Out.bListensForPress = Binding->InputEvent == IE_Pressed;
				Out.bViaInputAction = bViaInputAction;
			}
			return true;
		}
	};
}

class FInputXRayCommonUIModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		IModularFeatures::Get().RegisterModularFeature(IInputXRayUIRouterProbe::GetModularFeatureName(), &Probe);
	}

	virtual void ShutdownModule() override
	{
		IModularFeatures::Get().UnregisterModularFeature(IInputXRayUIRouterProbe::GetModularFeatureName(), &Probe);
	}

private:
	InputXRayCommonUI::FCommonUIRouterProbe Probe;
};

IMPLEMENT_MODULE(FInputXRayCommonUIModule, InputXRayCommonUI)
