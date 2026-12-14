// Copyright (c) Input X-Ray contributors. MIT License, see LICENSE.

#include "InputXRayStore.h"

FInputXRayStore& FInputXRayStore::Get()
{
	static FInputXRayStore Instance;
	return Instance;
}

void FInputXRayStore::AddRawEvent(FInputXRayRawKeyEvent&& Event)
{
	check(IsInGameThread());
	if (RawEvents.Num() >= MaxRawEvents)
	{
		RawEvents.RemoveAt(0, RawEvents.Num() - MaxRawEvents + 1, EAllowShrinking::No);
	}
	RawEvents.Add(MoveTemp(Event));
	++Serial;
}

TSharedRef<FInputXRayPress> FInputXRayStore::AddPress(const FKey& Key, const FString& ClientLabel, uint32 UserIndex, double Time)
{
	check(IsInGameThread());
	if (Presses.Num() >= MaxPresses)
	{
		Presses.RemoveAt(0, Presses.Num() - MaxPresses + 1, EAllowShrinking::No);
	}

	TSharedRef<FInputXRayPress> Press = MakeShared<FInputXRayPress>();
	Press->Id = NextPressId++;
	Press->Key = Key;
	Press->ClientLabel = ClientLabel;
	Press->UserIndex = UserIndex;
	Press->PressTime = Time;
	Presses.Add(Press);
	++Serial;
	return Press;
}

void FInputXRayStore::Clear()
{
	check(IsInGameThread());
	RawEvents.Reset();
	Presses.Reset();
	++Serial;
}
