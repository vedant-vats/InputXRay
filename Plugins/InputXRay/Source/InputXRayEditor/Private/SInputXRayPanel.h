// Copyright (c) Input X-Ray contributors. MIT License, see LICENSE.

#pragma once

#include "CoreMinimal.h"
#include "InputXRayTypes.h"
#include "Styling/SlateBrush.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Views/SListView.h"

class SBox;
class SVerticalBox;
class ITableRow;
class STableViewBase;
template <typename OptionType> class SComboBox;

/**
 * The Input X-Ray tab, laid out like the approved mockup:
 * top bar | recent presses (left) | step chain, why and fix (middle) | mapping contexts (right).
 * Repeated presses with the same result share one row with a count, and everything updates in place.
 */
class SInputXRayPanel : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SInputXRayPanel) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

private:
	using FPressPtr = TSharedPtr<FInputXRayPress>;
	using FRawPtr = TSharedPtr<FInputXRayRawKeyEvent>;

	/** Consecutive presses of one key with one result. */
	struct FPressGroup
	{
		/** Id of the oldest press in the run: stays the same while the run grows. */
		int32 Id = 0;
		FPressPtr Latest;
		int32 Count = 0;
	};
	using FGroupPtr = TSharedPtr<FPressGroup>;

	// Polling (at most every 0.1 s, never per key event)
	EActiveTimerReturnType Poll(double InCurrentTime, float InDeltaTime);
	void RefreshFromStore();
	void RebuildGroups();
	void RebuildGroupList();
	void RefreshSelection(bool bForce);
	static FString OutcomeKey(const FInputXRayPress& Press);
	static FString ContentSignature(const FInputXRayPress& Press);

	// Top bar
	static bool IsPlaying();
	TSharedRef<SWidget> MakeTopBar();
	TSharedRef<SWidget> MakeClientPicker();
	FText GetClientFilterText() const;

	// Left column
	TSharedRef<SWidget> MakeGroupRow(const FGroupPtr& Group);
	void SelectGroup(const FGroupPtr& Group);

	// Middle and right columns, rebuilt only when the shown result changes
	TSharedRef<SWidget> MakeHeading();
	TSharedRef<SWidget> MakeStepChain(const FInputXRayPress& Press);
	TSharedRef<SWidget> MakeStepCard(int32 Number, const FString& Title, EInputXRayStepState State, const FString& Value, const FString& Status);
	TSharedRef<SWidget> MakeWhyBox(const FInputXRayPress& Press);
	TSharedRef<SWidget> MakeFooter(const FInputXRayPress& Press);
	TSharedRef<SWidget> MakeContexts(const FInputXRayPress& Press);
	TSharedRef<SWidget> MakeTechnicalDetails(const FInputXRayPress& Press);
	TSharedRef<ITableRow> MakeRawRow(FRawPtr Item, const TSharedRef<STableViewBase>& OwnerTable);

	// Actions
	static const FInputXRayStep* FindBlocker(const FInputXRayPress& Press);
	static FSoftObjectPath AssetToOpen(const FInputXRayPress& Press);
	static FString BuildReport(const FInputXRayPress& Press, int32 Count);

	FPressPtr GetShownPress() const;

	// Data
	TArray<FGroupPtr> Groups;
	TMap<int32, FGroupPtr> GroupsById;
	TArray<int32> ListedGroupIds;
	FGroupPtr SelectedGroup;
	/** True until someone picks an older result; then the view stays on their pick. */
	bool bFollowLatest = true;
	FString ShownSignature;
	uint32 LastSerial = MAX_uint32;

	TArray<TSharedPtr<FString>> ClientOptions;
	TSharedPtr<FString> ClientFilter;
	TSharedPtr<SComboBox<TSharedPtr<FString>>> ClientPicker;

	TArray<FRawPtr> RawItems;
	TSharedPtr<SListView<FRawPtr>> RawList;
	bool bRawLogOpen = false;

	// Widgets that get new content
	TSharedPtr<SVerticalBox> GroupListBox;
	TSharedPtr<SBox> MainBox;
	TSharedPtr<SBox> DetailsBox;
	TSharedPtr<SBox> RightBox;

	// Brushes for the mockup's look (owned here so they outlive every widget using them)
	TArray<TUniquePtr<FSlateBrush>> OwnedBrushes;
	const FSlateBrush* BackgroundBrush = nullptr;
	const FSlateBrush* BarBrush = nullptr;
	const FSlateBrush* LineBrush = nullptr;
	const FSlateBrush* CardBrush = nullptr;
	const FSlateBrush* BlockedCardBrush = nullptr;
	const FSlateBrush* DimCardBrush = nullptr;
	const FSlateBrush* ChipBrush = nullptr;
	const FSlateBrush* RowBrush = nullptr;
	const FSlateBrush* SelectedRowBrush = nullptr;
};
