// Copyright (c) Input X-Ray contributors. MIT License, see LICENSE.

#include "InputXRaySlateRouting.h"

#include "Input/Events.h"
#include "Input/Reply.h"
#include "InputXRayWidgetUtils.h"
#include "Widgets/SWidget.h"

FInputXRaySlateRouting* FInputXRaySlateRouting::Instance = nullptr;
int32 FInputXRaySlateRouting::Users = 0;

void FInputXRaySlateRouting::AddUser()
{
	check(IsInGameThread());
	if (Users++ == 0)
	{
		Instance = new FInputXRaySlateRouting();
#if WITH_SLATE_DEBUGGING
		FSlateDebugging::RegisterWidgetInputRoutingEvent(Instance);
#endif
	}
}

void FInputXRaySlateRouting::RemoveUser()
{
	check(IsInGameThread());
	if (Users > 0 && --Users == 0)
	{
#if WITH_SLATE_DEBUGGING
		FSlateDebugging::UnregisterWidgetInputRoutingEvent(Instance);
#endif
		delete Instance;
		Instance = nullptr;
	}
}

FInputXRaySlateRouting* FInputXRaySlateRouting::Get()
{
	return Instance;
}

TSharedPtr<FInputXRayRoutingRecord> FInputXRaySlateRouting::GetCurrentRecord() const
{
	return Stack.Num() ? Stack.Last() : nullptr;
}

#if WITH_SLATE_DEBUGGING

namespace InputXRay
{
	static bool IsButtonDown(ESlateDebuggingInputEvent Type)
	{
		return Type == ESlateDebuggingInputEvent::KeyDown
			|| Type == ESlateDebuggingInputEvent::MouseButtonDown
			|| Type == ESlateDebuggingInputEvent::MouseButtonDoubleClick;
	}

	/** Only the events that decide where a key or button press goes. */
	static bool IsRecordedPhase(ESlateDebuggingInputEvent Type)
	{
		switch (Type)
		{
		case ESlateDebuggingInputEvent::PreviewKeyDown:
		case ESlateDebuggingInputEvent::KeyDown:
		case ESlateDebuggingInputEvent::PreviewMouseButtonDown:
		case ESlateDebuggingInputEvent::MouseButtonDown:
		case ESlateDebuggingInputEvent::MouseButtonDoubleClick:
			return true;
		default:
			return false;
		}
	}

	static FName PhaseName(ESlateDebuggingInputEvent Type)
	{
		switch (Type)
		{
		case ESlateDebuggingInputEvent::PreviewKeyDown:         return TEXT("OnPreviewKeyDown");
		case ESlateDebuggingInputEvent::KeyDown:                return TEXT("OnKeyDown");
		case ESlateDebuggingInputEvent::PreviewMouseButtonDown: return TEXT("OnPreviewMouseButtonDown");
		case ESlateDebuggingInputEvent::MouseButtonDown:        return TEXT("OnMouseButtonDown");
		case ESlateDebuggingInputEvent::MouseButtonDoubleClick: return TEXT("OnMouseButtonDoubleClick");
		default:                                                return NAME_None;
		}
	}
}

void FInputXRaySlateRouting::OnProcessInput(ESlateDebuggingInputEvent InputEventType, const FInputEvent& Event)
{
	if (!InputXRay::IsButtonDown(InputEventType))
	{
		Stack.Add(nullptr);
		return;
	}

	TSharedPtr<FInputXRayRoutingRecord> Record = MakeShared<FInputXRayRoutingRecord>();
	Record->UserIndex = Event.GetUserIndex();
	Record->Key = InputEventType == ESlateDebuggingInputEvent::KeyDown
		? static_cast<const FKeyEvent&>(Event).GetKey()
		: static_cast<const FPointerEvent&>(Event).GetEffectingButton();
	Stack.Add(Record);
}

void FInputXRaySlateRouting::OnPreProcessInput(ESlateDebuggingInputEvent InputEventType, const TCHAR* InputPrecessorName, bool bHandled)
{
	FInputXRayRoutingRecord* Record = Stack.Num() ? Stack.Last().Get() : nullptr;
	if (Record && bHandled && !Record->bConsumedByPreprocessor)
	{
		Record->bConsumedByPreprocessor = true;
		Record->ConsumedByPreprocessor = InputPrecessorName ? FString(InputPrecessorName) : FString();
	}
}

void FInputXRaySlateRouting::OnInputEvent(ESlateDebuggingInputEvent InputEventType, const FReply& InReply, const TSharedPtr<SWidget>& HandlerWidget)
{
	FInputXRayRoutingRecord* Record = Stack.Num() ? Stack.Last().Get() : nullptr;
	if (!Record || !InputXRay::IsRecordedPhase(InputEventType) || !HandlerWidget.IsValid())
	{
		return;
	}

	FInputXRayWidgetVisit& Visit = Record->Visits.AddDefaulted_GetRef();
	Visit.Phase = InputXRay::PhaseName(InputEventType);
	Visit.Widget = HandlerWidget.Get();
	Visit.bHandled = InReply.IsEventHandled();
	Visit.bDisabled = !HandlerWidget->IsEnabled();

	for (TSharedPtr<SWidget> Parent = HandlerWidget->GetParentWidget(); Parent.IsValid(); Parent = Parent->GetParentWidget())
	{
		Visit.Ancestors.Add(Parent.Get());
	}

	// Describing every visited widget is cheap enough, and the widget may be destroyed by the click itself.
	Visit.Description = InputXRay::DescribeWidget(HandlerWidget.Get());
}

void FInputXRaySlateRouting::OnInputProcessed(ESlateDebuggingInputEvent InputEventType)
{
	if (Stack.Num())
	{
		if (FInputXRayRoutingRecord* Record = Stack.Last().Get())
		{
			Record->bComplete = true;
		}
		Stack.Pop(EAllowShrinking::No);
	}
}

#endif // WITH_SLATE_DEBUGGING
