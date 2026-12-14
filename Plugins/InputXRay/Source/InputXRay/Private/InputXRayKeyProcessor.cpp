// Copyright (c) Input X-Ray contributors. MIT License, see LICENSE.

#include "InputXRayKeyProcessor.h"

#include "Input/Events.h"
#include "InputXRaySubsystem.h"

const TCHAR* FInputXRayKeyProcessor::DebugName = TEXT("InputXRay");

FInputXRayKeyProcessor::FInputXRayKeyProcessor(UInputXRaySubsystem* InOwner)
	: Owner(InOwner)
{
}

bool FInputXRayKeyProcessor::HandleKeyDownEvent(FSlateApplication& SlateApp, const FKeyEvent& InKeyEvent)
{
	if (UInputXRaySubsystem* Subsystem = Owner.Get())
	{
		Subsystem->HandleRawKey(InKeyEvent, /*bDown*/ true);
	}
	return false;
}

bool FInputXRayKeyProcessor::HandleKeyUpEvent(FSlateApplication& SlateApp, const FKeyEvent& InKeyEvent)
{
	if (UInputXRaySubsystem* Subsystem = Owner.Get())
	{
		Subsystem->HandleRawKey(InKeyEvent, /*bDown*/ false);
	}
	return false;
}

bool FInputXRayKeyProcessor::HandleMouseButtonDownEvent(FSlateApplication& SlateApp, const FPointerEvent& MouseEvent)
{
	if (UInputXRaySubsystem* Subsystem = Owner.Get())
	{
		Subsystem->HandleRawMouseButton(MouseEvent, /*bDown*/ true);
	}
	return false;
}

bool FInputXRayKeyProcessor::HandleMouseButtonUpEvent(FSlateApplication& SlateApp, const FPointerEvent& MouseEvent)
{
	if (UInputXRaySubsystem* Subsystem = Owner.Get())
	{
		Subsystem->HandleRawMouseButton(MouseEvent, /*bDown*/ false);
	}
	return false;
}

bool FInputXRayKeyProcessor::HandleMouseButtonDoubleClickEvent(FSlateApplication& SlateApp, const FPointerEvent& MouseEvent)
{
	// Slate sends a double click instead of the second button-down. Treat it as a press.
	if (UInputXRaySubsystem* Subsystem = Owner.Get())
	{
		Subsystem->HandleRawMouseButton(MouseEvent, /*bDown*/ true);
	}
	return false;
}
