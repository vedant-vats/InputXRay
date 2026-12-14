// Copyright (c) Input X-Ray contributors. MIT License, see LICENSE.

#include "SInputXRayPanel.h"

#include "Brushes/SlateColorBrush.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Editor.h"
#include "HAL/PlatformApplicationMisc.h"
#include "InputXRayStore.h"
#include "Misc/DateTime.h"
#include "Styling/AppStyle.h"
#include "Styling/CoreStyle.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SExpandableArea.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/STableRow.h"

#define LOCTEXT_NAMESPACE "InputXRayPanel"

namespace InputXRayPanel
{
	// The mockup's palette. Red is used only for what stopped the key.
	static FLinearColor Hex(const TCHAR* Value) { return FLinearColor::FromSRGBColor(FColor::FromHex(Value)); }
	static const FLinearColor& Background() { static const FLinearColor C = Hex(TEXT("0E0E0E")); return C; }
	static const FLinearColor& Bar()        { static const FLinearColor C = Hex(TEXT("1A1A1A")); return C; }
	static const FLinearColor& Line()       { static const FLinearColor C = Hex(TEXT("2B2B2B")); return C; }
	static const FLinearColor& Accent()     { static const FLinearColor C = Hex(TEXT("4AA3FF")); return C; }
	static const FLinearColor& Red()        { static const FLinearColor C = Hex(TEXT("FF6B5E")); return C; }
	static const FLinearColor& Green()      { static const FLinearColor C = Hex(TEXT("4CC38A")); return C; }
	static const FLinearColor& TextColor()  { static const FLinearColor C = Hex(TEXT("E6E6E6")); return C; }
	static const FLinearColor& Grey()       { static const FLinearColor C = Hex(TEXT("8C8C8C")); return C; }

	// 13 px body text.
	static FSlateFontInfo Font(int32 Size = 10) { return FCoreStyle::GetDefaultFontStyle("Regular", Size); }
	static FSlateFontInfo Bold(int32 Size = 10) { return FCoreStyle::GetDefaultFontStyle("Bold", Size); }
	static FSlateFontInfo Mono(int32 Size = 9)  { return FCoreStyle::GetDefaultFontStyle("Mono", Size); }

	static constexpr float Gap = 16.f;

	static TSharedRef<STextBlock> Label(const FText& Text, const FLinearColor& Color = TextColor(), const FSlateFontInfo& InFont = Font())
	{
		return SNew(STextBlock).Text(Text).Font(InFont).ColorAndOpacity(Color).AutoWrapText(true);
	}

	static TSharedRef<STextBlock> SectionTitle(const FText& Text)
	{
		return SNew(STextBlock).Text(Text).Font(Bold(9)).ColorAndOpacity(Grey());
	}

	static FText Str(const FString& Value) { return FText::FromString(Value); }

	static FString FormatSeconds(double Seconds)
	{
		return FString::Printf(TEXT("%.2f s"), Seconds);
	}

	/** The six cards of the mockup, and which analysis steps each one covers. */
	struct FCardDef
	{
		const TCHAR* Title;
		TArray<const TCHAR*> Steps;
	};
	static const TArray<FCardDef>& Cards()
	{
		static const TArray<FCardDef> Defs = {
			{ TEXT("Key"),              { TEXT("Raw input") } },
			{ TEXT("UI focus"),         { TEXT("Keyboard focus"), TEXT("Cursor"), TEXT("Input preprocessors"), TEXT("Slate widgets") } },
			{ TEXT("Common UI"),        { TEXT("Input mode"), TEXT("Game viewport client") } },
			{ TEXT("Controller"),       { TEXT("Player input") } },
			{ TEXT("Mapping contexts"), { TEXT("Mapping contexts") } },
			{ TEXT("Action"),           { TEXT("Action triggers"), TEXT("Bindings") } },
		};
		return Defs;
	}

	static bool IsBlocked(const FInputXRayPress& Press)
	{
		for (const FInputXRayStep& Step : Press.Steps)
		{
			if (Step.State == EInputXRayStepState::Blocked)
			{
				return true;
			}
		}
		return false;
	}

	static FString ActionOrKey(const FInputXRayPress& Press)
	{
		return Press.ActionLabel.IsEmpty() ? Press.Key.GetDisplayName().ToString() : Press.ActionLabel;
	}
}

using namespace InputXRayPanel;

// ---------------------------------------------------------------------------------------------------------------------
// Construction

void SInputXRayPanel::Construct(const FArguments& InArgs)
{
	auto AddBrush = [this](FSlateBrush* Brush) -> const FSlateBrush*
	{
		OwnedBrushes.Emplace(Brush);
		return Brush;
	};
	BackgroundBrush  = AddBrush(new FSlateColorBrush(Background()));
	BarBrush         = AddBrush(new FSlateColorBrush(Bar()));
	LineBrush        = AddBrush(new FSlateColorBrush(Line()));
	CardBrush        = AddBrush(new FSlateRoundedBoxBrush(Bar(), 6.f, Line(), 1.f));
	BlockedCardBrush = AddBrush(new FSlateRoundedBoxBrush(FLinearColor::LerpUsingHSV(Bar(), Red(), 0.12f), 6.f, Red(), 1.f));
	DimCardBrush     = AddBrush(new FSlateRoundedBoxBrush(Background(), 6.f, Line(), 1.f));
	ChipBrush        = AddBrush(new FSlateRoundedBoxBrush(Line(), 4.f));
	RowBrush         = AddBrush(new FSlateRoundedBoxBrush(Background(), 4.f, Background(), 1.f));
	SelectedRowBrush = AddBrush(new FSlateRoundedBoxBrush(Bar(), 4.f, Accent(), 1.f));

	ClientFilter = MakeShared<FString>(TEXT("All clients"));
	ClientOptions.Add(ClientFilter);

	ChildSlot
	[
		SNew(SBorder)
		.BorderImage(BackgroundBrush)
		.Padding(0.f)
		[
			SNew(SVerticalBox)

			// 1. Top bar
			+ SVerticalBox::Slot().AutoHeight()[ MakeTopBar() ]
			+ SVerticalBox::Slot().AutoHeight()[ SNew(SBox).HeightOverride(1.f)[ SNew(SImage).Image(LineBrush) ] ]

			// 2. Three columns
			+ SVerticalBox::Slot()
			.FillHeight(1.f)
			[
				SNew(SHorizontalBox)

				// Left: recent presses
				+ SHorizontalBox::Slot()
				.AutoWidth()
				[
					SNew(SBox)
					.WidthOverride(220.f)
					[
						SNew(SBorder)
						.BorderImage(BarBrush)
						.Padding(FMargin(12.f, Gap))
						[
							SNew(SVerticalBox)
							+ SVerticalBox::Slot()
							.AutoHeight()
							.Padding(0.f, 0.f, 0.f, 10.f)
							[
								SectionTitle(LOCTEXT("Recent", "RECENT PRESSES"))
							]
							+ SVerticalBox::Slot()
							.FillHeight(1.f)
							[
								SNew(SScrollBox)
								+ SScrollBox::Slot()
								[
									SAssignNew(GroupListBox, SVerticalBox)
								]
							]
						]
					]
				]
				+ SHorizontalBox::Slot().AutoWidth()[ SNew(SBox).WidthOverride(1.f)[ SNew(SImage).Image(LineBrush) ] ]

				// Middle: what happened
				+ SHorizontalBox::Slot()
				.FillWidth(1.f)
				[
					SNew(SScrollBox)
					+ SScrollBox::Slot()
					.Padding(FMargin(24.f, 20.f))
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot()
						.AutoHeight()
						[
							SAssignNew(MainBox, SBox)
						]

						// 3. Technical extras, collapsed
						+ SVerticalBox::Slot()
						.AutoHeight()
						.Padding(0.f, 24.f, 0.f, 0.f)
						[
							SNew(SExpandableArea)
							.InitiallyCollapsed(true)
							.BorderImage(CardBrush)
							.BodyBorderImage(CardBrush)
							.AreaTitle(LOCTEXT("ShowDetails", "Show details"))
							.AreaTitleFont(Bold(10))
							.HeaderPadding(FMargin(12.f, 8.f))
							.Padding(FMargin(12.f, 8.f))
							.BodyContent()
							[
								SNew(SVerticalBox)
								+ SVerticalBox::Slot()
								.AutoHeight()
								[
									SAssignNew(DetailsBox, SBox)
								]
								+ SVerticalBox::Slot()
								.AutoHeight()
								.Padding(0.f, 12.f, 0.f, 0.f)
								[
									SNew(SExpandableArea)
									.InitiallyCollapsed(true)
									.BorderImage(DimCardBrush)
									.BodyBorderImage(DimCardBrush)
									.AreaTitle(LOCTEXT("RawLog", "Raw log"))
									.AreaTitleFont(Bold(9))
									.OnAreaExpansionChanged_Lambda([this](bool bExpanded)
									{
										bRawLogOpen = bExpanded;
										RefreshFromStore();
									})
									.BodyContent()
									[
										SNew(SBox)
										.MaxDesiredHeight(220.f)
										[
											SAssignNew(RawList, SListView<FRawPtr>)
											.ListItemsSource(&RawItems)
											.SelectionMode(ESelectionMode::None)
											.OnGenerateRow(this, &SInputXRayPanel::MakeRawRow)
										]
									]
								]
							]
						]
					]
				]
				+ SHorizontalBox::Slot().AutoWidth()[ SNew(SBox).WidthOverride(1.f)[ SNew(SImage).Image(LineBrush) ] ]

				// Right: mapping contexts and input mode
				+ SHorizontalBox::Slot()
				.AutoWidth()
				[
					SNew(SBox)
					.WidthOverride(300.f)
					[
						SNew(SBorder)
						.BorderImage(BarBrush)
						.Padding(FMargin(Gap))
						[
							SNew(SScrollBox)
							+ SScrollBox::Slot()
							[
								SAssignNew(RightBox, SBox)
							]
						]
					]
				]
			]
		]
	];

	RefreshFromStore();
	RefreshSelection(true);
	RegisterActiveTimer(0.1f, FWidgetActiveTimerDelegate::CreateSP(this, &SInputXRayPanel::Poll));
}

// ---------------------------------------------------------------------------------------------------------------------
// Top bar

bool SInputXRayPanel::IsPlaying()
{
	return GEditor && GEditor->PlayWorld != nullptr;
}

TSharedRef<SWidget> SInputXRayPanel::MakeTopBar()
{
	return SNew(SBorder)
		.BorderImage(BarBrush)
		.Padding(FMargin(Gap, 10.f))
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.f, 0.f, 8.f, 0.f)
			[
				SNew(SImage)
				.Image(FAppStyle::GetBrush("Debug"))
				.ColorAndOpacity(Accent())
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock).Text(LOCTEXT("Title", "Input X-Ray")).Font(Bold(11)).ColorAndOpacity(TextColor())
			]
			+ SHorizontalBox::Slot()
			.FillWidth(1.f)
			.VAlign(VAlign_Center)
			.Padding(12.f, 0.f)
			[
				SNew(STextBlock).Text(LOCTEXT("Subtitle", "Why didn't my input fire?")).Font(Font()).ColorAndOpacity(Grey())
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.f, 0.f, Gap, 0.f)
			[
				MakeClientPicker()
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.f, 0.f, 6.f, 0.f)
			[
				SNew(SImage)
				.Image(FAppStyle::GetBrush("Icons.FilledCircle"))
				.DesiredSizeOverride(FVector2D(8.f, 8.f))
				.ColorAndOpacity_Lambda([]() { return FSlateColor(IsPlaying() ? Red() : Grey()); })
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.f, 0.f, Gap, 0.f)
			[
				SNew(STextBlock)
				.Font(Font())
				.Text_Lambda([]() { return IsPlaying() ? LOCTEXT("Recording", "Recording") : LOCTEXT("NotPlaying", "Not playing"); })
				.ColorAndOpacity_Lambda([]() { return FSlateColor(IsPlaying() ? TextColor() : Grey()); })
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				SNew(SButton)
				.ButtonStyle(FAppStyle::Get(), "Button")
				.ToolTipText(LOCTEXT("ClearTip", "Forget every press recorded so far."))
				.OnClicked_Lambda([]()
				{
					FInputXRayStore::Get().Clear();
					return FReply::Handled();
				})
				[
					SNew(STextBlock).Text(LOCTEXT("Clear", "Clear")).Font(Font())
				]
			]
		];
}

TSharedRef<SWidget> SInputXRayPanel::MakeClientPicker()
{
	return SAssignNew(ClientPicker, SComboBox<TSharedPtr<FString>>)
		.OptionsSource(&ClientOptions)
		.InitiallySelectedItem(ClientFilter)
		.ToolTipText(LOCTEXT("ClientTip", "Show presses from one Play-In-Editor window only."))
		.OnGenerateWidget_Lambda([](TSharedPtr<FString> Option)
		{
			return SNew(STextBlock).Text(Str(Option.IsValid() ? *Option : FString())).Font(Font());
		})
		.OnSelectionChanged_Lambda([this](TSharedPtr<FString> Option, ESelectInfo::Type)
		{
			if (Option.IsValid())
			{
				ClientFilter = Option;
				bFollowLatest = true;
				RebuildGroups();
				RefreshSelection(true);
			}
		})
		[
			SNew(STextBlock).Text(this, &SInputXRayPanel::GetClientFilterText).Font(Font())
		];
}

FText SInputXRayPanel::GetClientFilterText() const
{
	return Str(ClientFilter.IsValid() ? *ClientFilter : FString());
}

// ---------------------------------------------------------------------------------------------------------------------
// Polling and grouping

EActiveTimerReturnType SInputXRayPanel::Poll(double InCurrentTime, float InDeltaTime)
{
	const uint32 Serial = FInputXRayStore::Get().GetSerial();
	if (Serial != LastSerial)
	{
		LastSerial = Serial;
		RefreshFromStore();
	}
	return EActiveTimerReturnType::Continue;
}

void SInputXRayPanel::RefreshFromStore()
{
	const FInputXRayStore& Store = FInputXRayStore::Get();

	// Client picker options: only rebuilt when a new client shows up.
	TArray<FString> Labels;
	for (const TSharedRef<FInputXRayPress>& Press : Store.GetPresses())
	{
		Labels.AddUnique(Press->ClientLabel);
	}
	bool bOptionsChanged = Labels.Num() + 1 != ClientOptions.Num();
	for (int32 Index = 0; !bOptionsChanged && Index < Labels.Num(); ++Index)
	{
		bOptionsChanged = *ClientOptions[Index + 1] != Labels[Index];
	}
	if (bOptionsChanged)
	{
		const FString Current = *ClientFilter;
		ClientOptions.SetNum(1);
		for (const FString& Label : Labels)
		{
			ClientOptions.Add(MakeShared<FString>(Label));
			if (Label == Current)
			{
				ClientFilter = ClientOptions.Last();
			}
		}
		if (!ClientOptions.Contains(ClientFilter))
		{
			ClientFilter = ClientOptions[0];
		}
		if (ClientPicker.IsValid())
		{
			ClientPicker->RefreshOptions();
		}
	}

	// The raw log is only kept up to date while it is open.
	if (bRawLogOpen && RawList.IsValid())
	{
		RawItems.Reset();
		const TArray<FInputXRayRawKeyEvent>& Raw = Store.GetRawEvents();
		for (int32 Index = Raw.Num() - 1; Index >= 0; --Index)
		{
			RawItems.Add(MakeShared<FInputXRayRawKeyEvent>(Raw[Index]));
		}
		RawList->RequestListRefresh();
	}

	RebuildGroups();
	RefreshSelection(false);
}

FString SInputXRayPanel::OutcomeKey(const FInputXRayPress& Press)
{
	const FInputXRayStep* Blocker = FindBlocker(Press);
	return FString::Printf(TEXT("%s|%s|%d|%s|%s|%s"), *Press.Key.ToString(), *Press.ClientLabel, Press.bFired ? 1 : 0,
		Blocker ? *Blocker->Name : TEXT(""), Blocker ? *Blocker->Reason : TEXT(""), *Press.ActionLabel);
}

void SInputXRayPanel::RebuildGroups()
{
	const TArray<TSharedRef<FInputXRayPress>>& Presses = FInputXRayStore::Get().GetPresses();
	const bool bAllClients = ClientFilter == ClientOptions[0];

	// Newest first. A run is consecutive presses of one key and client with the same result.
	// A press still being watched joins the run above it while its result is not known yet.
	struct FRun { FPressPtr Latest; FPressPtr Representative; int32 OldestId = 0; int32 Count = 0; };
	TArray<FRun> Runs;
	for (int32 Index = Presses.Num() - 1; Index >= 0; --Index)
	{
		const TSharedRef<FInputXRayPress>& Press = Presses[Index];
		if (!bAllClients && Press->ClientLabel != *ClientFilter)
		{
			continue;
		}
		if (Runs.Num())
		{
			FRun& Run = Runs.Last();
			const FInputXRayPress& Rep = Run.Representative.IsValid() ? *Run.Representative : *Run.Latest;
			const bool bSameKey = Rep.Key == Press->Key && Rep.ClientLabel == Press->ClientLabel;
			const bool bEitherOpen = Press->bOpen || !Run.Representative.IsValid();
			if (bSameKey && (bEitherOpen || OutcomeKey(Rep) == OutcomeKey(*Press)))
			{
				++Run.Count;
				Run.OldestId = Press->Id;
				if (!Run.Representative.IsValid() && !Press->bOpen)
				{
					Run.Representative = Press;
				}
				continue;
			}
		}
		FRun& Run = Runs.AddDefaulted_GetRef();
		Run.Latest = Press;
		Run.Representative = Press->bOpen ? FPressPtr() : FPressPtr(Press);
		Run.OldestId = Press->Id;
		Run.Count = 1;
	}

	// Reuse group objects so rows update in place instead of being rebuilt.
	TMap<int32, FGroupPtr> NewById;
	Groups.Reset();
	for (const FRun& Run : Runs)
	{
		FGroupPtr Group = GroupsById.FindRef(Run.OldestId);
		if (!Group.IsValid())
		{
			Group = MakeShared<FPressGroup>();
			Group->Id = Run.OldestId;
		}
		Group->Latest = Run.Latest;
		Group->Count = Run.Count;
		NewById.Add(Group->Id, Group);
		Groups.Add(Group);
	}
	GroupsById = MoveTemp(NewById);

	TArray<int32> Ids;
	for (const FGroupPtr& Group : Groups)
	{
		Ids.Add(Group->Id);
	}
	if (Ids != ListedGroupIds)
	{
		ListedGroupIds = Ids;
		RebuildGroupList();
	}
}

void SInputXRayPanel::RebuildGroupList()
{
	if (!GroupListBox.IsValid())
	{
		return;
	}
	GroupListBox->ClearChildren();
	if (Groups.IsEmpty())
	{
		GroupListBox->AddSlot()
		.AutoHeight()
		[
			Label(LOCTEXT("Empty", "Press Play, click the game window, then press the key that isn't working."), Grey())
		];
		return;
	}
	for (const FGroupPtr& Group : Groups)
	{
		GroupListBox->AddSlot()
		.AutoHeight()
		.Padding(0.f, 0.f, 0.f, 4.f)
		[
			MakeGroupRow(Group)
		];
	}
}

void SInputXRayPanel::RefreshSelection(bool bForce)
{
	if (bFollowLatest || !SelectedGroup.IsValid() || !GroupsById.Contains(SelectedGroup->Id))
	{
		SelectedGroup = Groups.Num() ? Groups[0] : nullptr;
		bFollowLatest = true;
	}

	// Redraw only when the shown result changes, not on every press or frame.
	const FPressPtr Press = GetShownPress();
	const FString Signature = Press.IsValid() ? ContentSignature(*Press) : FString();
	if (!bForce && Signature == ShownSignature)
	{
		return;
	}
	ShownSignature = Signature;

	if (!Press.IsValid())
	{
		MainBox->SetContent(
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				Label(LOCTEXT("NothingYet", "Nothing to show yet"), TextColor(), Bold(14))
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.f, 8.f, 0.f, 0.f)
			[
				Label(LOCTEXT("NothingYetHint", "Press Play, click inside the game window, and press the key that isn't working."), Grey())
			]);
		DetailsBox->SetContent(Label(LOCTEXT("NoDetails", "No press selected."), Grey()));
		RightBox->SetContent(SNullWidget::NullWidget);
		return;
	}

	MainBox->SetContent(
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[ MakeHeading() ]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 20.f, 0.f, 0.f)[ MakeStepChain(*Press) ]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 24.f, 0.f, 0.f)[ MakeWhyBox(*Press) ]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 12.f, 0.f, 0.f)[ MakeFooter(*Press) ]);
	DetailsBox->SetContent(MakeTechnicalDetails(*Press));
	RightBox->SetContent(MakeContexts(*Press));
}

FString SInputXRayPanel::ContentSignature(const FInputXRayPress& Press)
{
	// Everything that changes what is drawn, except the time and hold of the newest press (bound live).
	FString Signature = OutcomeKey(Press) + (Press.bOpen ? TEXT("|open|") : TEXT("|done|")) + Press.Verdict;
	for (const FInputXRayStep& Step : Press.Steps)
	{
		Signature += FString::Printf(TEXT("|%s:%d:%s:%s"), *Step.Name, static_cast<int32>(Step.State), *Step.Short, *Step.Reason);
		if (!Press.bOpen)
		{
			Signature += Step.Text;
		}
	}
	for (const FInputXRayContextRow& Row : Press.Contexts)
	{
		Signature += FString::Printf(TEXT("|%s:%d:%d"), *Row.Name, Row.Priority, Row.bBlocking ? 1 : 0);
	}
	Signature += Press.PlayerInputMode + Press.CommonUIMode + Press.PawnName;
	return Signature;
}

SInputXRayPanel::FPressPtr SInputXRayPanel::GetShownPress() const
{
	return SelectedGroup.IsValid() ? SelectedGroup->Latest : nullptr;
}

// ---------------------------------------------------------------------------------------------------------------------
// Left column

TSharedRef<SWidget> SInputXRayPanel::MakeGroupRow(const FGroupPtr& Group)
{
	TWeakPtr<FPressGroup> Weak = Group;
	return SNew(SButton)
		.ButtonStyle(FAppStyle::Get(), "InvisibleButton")
		.ContentPadding(0.f)
		.OnClicked_Lambda([this, Weak]()
		{
			SelectGroup(Weak.Pin());
			return FReply::Handled();
		})
		[
			SNew(SBorder)
			.BorderImage_Lambda([this, Weak]() { return Weak.Pin() == SelectedGroup ? SelectedRowBrush : RowBrush; })
			.Padding(FMargin(8.f, 7.f))
			[
				SNew(SHorizontalBox)
				// Key chip
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					SNew(SBorder)
					.BorderImage(ChipBrush)
					.Padding(FMargin(6.f, 2.f))
					[
						SNew(STextBlock)
						.Font(Mono())
						.ColorAndOpacity(TextColor())
						.Text_Lambda([Weak]()
						{
							const FGroupPtr G = Weak.Pin();
							return G.IsValid() && G->Latest.IsValid() ? G->Latest->Key.GetDisplayName() : FText::GetEmpty();
						})
					]
				]
				// Action and count
				+ SHorizontalBox::Slot()
				.FillWidth(1.f)
				.VAlign(VAlign_Center)
				.Padding(8.f, 0.f, 4.f, 0.f)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						SNew(STextBlock)
						.Font(Font())
						.ColorAndOpacity(TextColor())
						.OverflowPolicy(ETextOverflowPolicy::Ellipsis)
						.Text_Lambda([Weak]()
						{
							const FGroupPtr G = Weak.Pin();
							if (!G.IsValid() || !G->Latest.IsValid())
							{
								return FText::GetEmpty();
							}
							return G->Latest->ActionLabel.IsEmpty() ? LOCTEXT("NoAction", "No action") : Str(G->Latest->ActionLabel);
						})
						.ToolTipText_Lambda([Weak]()
						{
							const FGroupPtr G = Weak.Pin();
							return G.IsValid() && G->Latest.IsValid() ? Str(G->Latest->Verdict) : FText::GetEmpty();
						})
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						SNew(STextBlock)
						.Font(Font(9))
						.ColorAndOpacity(Grey())
						.Text_Lambda([Weak]()
						{
							const FGroupPtr G = Weak.Pin();
							if (!G.IsValid() || !G->Latest.IsValid())
							{
								return FText::GetEmpty();
							}
							return G->Count > 1
								? FText::Format(LOCTEXT("CountClient", "×{0}  ·  {1}"), FText::AsNumber(G->Count), Str(G->Latest->ClientLabel))
								: Str(G->Latest->ClientLabel);
						})
					]
				]
				// Fired / Blocked
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Font(Bold(9))
					.Text_Lambda([Weak]()
					{
						const FGroupPtr G = Weak.Pin();
						if (!G.IsValid() || !G->Latest.IsValid() || G->Latest->bOpen)
						{
							return LOCTEXT("Watching", "...");
						}
						return IsBlocked(*G->Latest) ? LOCTEXT("Blocked", "Blocked") : G->Latest->bFired ? LOCTEXT("Fired", "Fired") : LOCTEXT("NoResult", "No action");
					})
					.ColorAndOpacity_Lambda([Weak]()
					{
						const FGroupPtr G = Weak.Pin();
						if (!G.IsValid() || !G->Latest.IsValid() || G->Latest->bOpen)
						{
							return FSlateColor(Grey());
						}
						return FSlateColor(IsBlocked(*G->Latest) ? Red() : G->Latest->bFired ? Green() : Grey());
					})
				]
			]
		];
}

void SInputXRayPanel::SelectGroup(const FGroupPtr& Group)
{
	if (!Group.IsValid())
	{
		return;
	}
	SelectedGroup = Group;
	// Picking the newest result goes back to following new presses.
	bFollowLatest = Groups.Num() && Groups[0] == Group;
	RefreshSelection(true);
}

// ---------------------------------------------------------------------------------------------------------------------
// Middle column

TSharedRef<SWidget> SInputXRayPanel::MakeHeading()
{
	// Bound live so repeat presses update the time, hold and count without a redraw.
	TWeakPtr<FPressGroup> Weak = SelectedGroup;
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(STextBlock)
			.Font(Bold(15))
			.ColorAndOpacity(TextColor())
			.AutoWrapText(true)
			.Text_Lambda([Weak]()
			{
				const FGroupPtr G = Weak.Pin();
				if (!G.IsValid() || !G->Latest.IsValid())
				{
					return FText::GetEmpty();
				}
				const FInputXRayPress& Press = *G->Latest;
				const FText Count = G->Count > 1 ? FText::Format(LOCTEXT("TimesSuffix", "  ×{0}"), FText::AsNumber(G->Count)) : FText::GetEmpty();
				return Press.ActionLabel.IsEmpty()
					? FText::Format(LOCTEXT("HeadingNoAction", "{0}{1}"), Press.Key.GetDisplayName(), Count)
					: FText::Format(LOCTEXT("Heading", "{0}  →  {1}{2}"), Press.Key.GetDisplayName(), Str(Press.ActionLabel), Count);
			})
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.f, 4.f, 0.f, 0.f)
		[
			SNew(STextBlock)
			.Font(Font())
			.ColorAndOpacity(Grey())
			.Text_Lambda([Weak]()
			{
				const FGroupPtr G = Weak.Pin();
				if (!G.IsValid() || !G->Latest.IsValid())
				{
					return FText::GetEmpty();
				}
				const FInputXRayPress& Press = *G->Latest;
				const double Now = FPlatformTime::Seconds();
				const FDateTime When = FDateTime::Now() - FTimespan::FromSeconds(Now - Press.PressTime);
				const FString Held = Press.ReleaseTime >= 0.0 ? FString::Printf(TEXT("held %s"), *FormatSeconds(Press.GetHeldSeconds(Now))) : FString(TEXT("still held"));
				return Str(FString::Printf(TEXT("%s   ·   %s   ·   %s"), *When.ToString(TEXT("%H:%M:%S")), *Held, *Press.ClientLabel));
			})
		];
}

TSharedRef<SWidget> SInputXRayPanel::MakeStepCard(int32 Number, const FString& Title, EInputXRayStepState State, const FString& Value, const FString& Status)
{
	const bool bBlocked = State == EInputXRayStepState::Blocked;
	const bool bDim = State == EInputXRayStepState::NotChecked || State == EInputXRayStepState::Pending;
	const bool bPassed = State == EInputXRayStepState::Passed;

	const FSlateBrush* StatusIcon = bBlocked ? FAppStyle::GetBrush("Icons.X")
		: bPassed ? FAppStyle::GetBrush("Icons.Check")
		: nullptr;
	const FLinearColor StatusColor = bBlocked ? Red() : bPassed ? Green() : Grey();

	return SNew(SBox)
		.WidthOverride(150.f)
		.MinDesiredHeight(112.f)
		[
			SNew(SBorder)
			.BorderImage(bBlocked ? BlockedCardBrush : bDim ? DimCardBrush : CardBrush)
			.Padding(FMargin(12.f, 10.f))
			.RenderOpacity(bDim ? 0.55f : 1.f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.Padding(0.f, 0.f, 6.f, 0.f)
					[
						SNew(STextBlock).Text(FText::AsNumber(Number)).Font(Mono()).ColorAndOpacity(bBlocked ? Red() : Grey())
					]
					+ SHorizontalBox::Slot()
					.FillWidth(1.f)
					[
						Label(Str(Title), bBlocked ? Red() : TextColor(), Bold(10))
					]
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.f, 8.f, 0.f, 0.f)
				[
					Label(Str(Value), bDim ? Grey() : TextColor(), Font(10))
				]
				+ SVerticalBox::Slot()
				.FillHeight(1.f)
				.VAlign(VAlign_Bottom)
				.Padding(0.f, 8.f, 0.f, 0.f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Top)
					.Padding(0.f, 2.f, 4.f, 0.f)
					[
						SNew(SImage)
						.Visibility(StatusIcon ? EVisibility::Visible : EVisibility::Collapsed)
						.Image(StatusIcon)
						.ColorAndOpacity(StatusColor)
						.DesiredSizeOverride(FVector2D(12.f, 12.f))
					]
					+ SHorizontalBox::Slot()
					.FillWidth(1.f)
					[
						Label(Str(Status), StatusColor, bBlocked ? Bold(9) : Font(9))
					]
				]
			]
		];
}

TSharedRef<SWidget> SInputXRayPanel::MakeStepChain(const FInputXRayPress& Press)
{
	TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
	const FInputXRayStep* Blocker = FindBlocker(Press);

	int32 Number = 0;
	for (const FCardDef& Card : Cards())
	{
		++Number;

		// The card's state is its worst step; its value comes from the step that decided it.
		EInputXRayStepState State = EInputXRayStepState::NotChecked;
		const FInputXRayStep* Deciding = nullptr;
		bool bAny = false;
		for (const FInputXRayStep& Step : Press.Steps)
		{
			if (!Card.Steps.Contains(Step.Name) || Step.State == EInputXRayStepState::Info)
			{
				continue;
			}
			bAny = true;
			if (Step.State == EInputXRayStepState::Blocked)
			{
				State = EInputXRayStepState::Blocked;
				Deciding = &Step;
				break;
			}
			if (Step.State == EInputXRayStepState::Pending && State != EInputXRayStepState::Blocked)
			{
				State = EInputXRayStepState::Pending;
				Deciding = &Step;
			}
			else if (Step.State == EInputXRayStepState::Passed && State == EInputXRayStepState::NotChecked)
			{
				State = EInputXRayStepState::Passed;
				Deciding = &Step;
			}
			else if (Step.State == EInputXRayStepState::Passed && State == EInputXRayStepState::Passed)
			{
				Deciding = &Step;
			}
		}
		if (!bAny)
		{
			State = EInputXRayStepState::NotChecked;
		}

		FString Value;
		FString Status;
		const int32 CardIndex = Number - 1;
		switch (State)
		{
		case EInputXRayStepState::Passed:
			Status = TEXT("Passed");
			Value = Deciding ? Deciding->Short : FString();
			if (CardIndex == 2 && !Press.bCommonUI)
			{
				Value = TEXT("Not used");
			}
			if (CardIndex == 5 && !Press.ActionLabel.IsEmpty())
			{
				Value = Press.ActionLabel;
			}
			break;
		case EInputXRayStepState::Blocked:
			Status = Deciding ? Deciding->Reason : FString();
			Value = Deciding ? Deciding->Short : FString();
			break;
		case EInputXRayStepState::Pending:
			Status = TEXT("Waiting...");
			Value = Deciding ? Deciding->Short : FString();
			break;
		default:
			Status = Blocker ? TEXT("Never reached") : TEXT("Not checked");
			Value = TEXT("—");
			break;
		}

		if (Number > 1)
		{
			Row->AddSlot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				SNew(SBox)
				.WidthOverride(18.f)
				.HeightOverride(1.f)
				[
					SNew(SImage).Image(LineBrush)
				]
			];
		}
		Row->AddSlot()
		.AutoWidth()
		[
			MakeStepCard(Number, Card.Title, State, Value, Status)
		];
	}

	return SNew(SScrollBox)
		.Orientation(Orient_Horizontal)
		.ScrollBarThickness(FVector2D(4.f, 4.f))
		+ SScrollBox::Slot()
		.Padding(0.f, 0.f, 0.f, 8.f)
		[
			Row
		];
}

TSharedRef<SWidget> SInputXRayPanel::MakeWhyBox(const FInputXRayPress& Press)
{
	const FInputXRayStep* Blocker = FindBlocker(Press);
	const FString Subject = ActionOrKey(Press);
	TSharedRef<SVerticalBox> Box = SNew(SVerticalBox);

	if (!Blocker)
	{
		FText Title;
		FText Body;
		if (Press.bOpen)
		{
			Title = FText::Format(LOCTEXT("WatchingTitle", "Watching {0}..."), Press.Key.GetDisplayName());
			Body = LOCTEXT("WatchingBody", "Let go of the key to see the result.");
		}
		else if (Press.bFired)
		{
			Title = FText::Format(LOCTEXT("WorkedTitle", "{0} worked"), Str(Subject));
			Body = LOCTEXT("WorkedBody", "Nothing to fix.");
		}
		else
		{
			Title = FText::Format(LOCTEXT("NoResultTitle", "{0} didn't fire"), Str(Subject));
			Body = Str(Press.Verdict);
		}
		Box->AddSlot().AutoHeight()[ Label(Title, Press.bFired ? Green() : TextColor(), Bold(12)) ];
		Box->AddSlot().AutoHeight().Padding(0.f, 8.f, 0.f, 0.f)[ Label(Body, Grey()) ];
	}
	else
	{
		Box->AddSlot()
		.AutoHeight()
		[
			Label(FText::Format(LOCTEXT("WhyTitle", "Why {0} didn't fire"), Str(Subject)), TextColor(), Bold(12))
		];
		Box->AddSlot()
		.AutoHeight()
		.Padding(0.f, 10.f, 0.f, 0.f)
		[
			Label(Str(Blocker->Plain), TextColor(), Font(11))
		];
		Box->AddSlot()
		.AutoHeight()
		.Padding(0.f, 6.f, 0.f, 0.f)
		[
			Label(Blocker->bProven
				? LOCTEXT("Sure", "Input X-Ray saw this happen.")
				: LOCTEXT("Guess", "This is Input X-Ray's best guess. Check it."), Grey())
		];

		// Fix, pick one: the plain fix first, then the other ways.
		TArray<FString> Fixes;
		if (!Blocker->PlainFix.IsEmpty())
		{
			Fixes.Add(Blocker->PlainFix);
		}
		for (const FString& Fix : Blocker->Fixes)
		{
			Fixes.AddUnique(Fix);
		}
		if (Fixes.Num())
		{
			Box->AddSlot()
			.AutoHeight()
			.Padding(0.f, 18.f, 0.f, 6.f)
			[
				SectionTitle(Fixes.Num() > 1 ? LOCTEXT("FixPick", "FIX, PICK ONE") : LOCTEXT("Fix", "HOW TO FIX"))
			];
			int32 Number = 0;
			for (const FString& Fix : Fixes)
			{
				Box->AddSlot()
				.AutoHeight()
				.Padding(0.f, 3.f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.Padding(0.f, 0.f, 8.f, 0.f)
					[
						SNew(STextBlock).Text(FText::AsNumber(++Number)).Font(Mono()).ColorAndOpacity(Accent())
					]
					+ SHorizontalBox::Slot()
					.FillWidth(1.f)
					[
						Label(Str(Fix))
					]
				];
			}
		}
	}

	// Buttons
	const FSoftObjectPath Asset = AssetToOpen(Press);
	TWeakPtr<FPressGroup> Weak = SelectedGroup;
	TSharedRef<SHorizontalBox> Buttons = SNew(SHorizontalBox);
	if (Asset.IsValid() && Blocker)
	{
		Buttons->AddSlot()
		.AutoWidth()
		.Padding(0.f, 0.f, 8.f, 0.f)
		[
			SNew(SButton)
			.ButtonStyle(FAppStyle::Get(), "PrimaryButton")
			.OnClicked_Lambda([Asset]()
			{
				if (GEditor)
				{
					if (UAssetEditorSubsystem* AssetEditors = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>())
					{
						AssetEditors->OpenEditorForAsset(Asset);
					}
				}
				return FReply::Handled();
			})
			[
				SNew(STextBlock).Font(Font()).Text(FText::Format(LOCTEXT("OpenAsset", "Open {0}"), Str(Asset.GetAssetName())))
			]
		];
	}
	if (!Press.bOpen)
	{
		Buttons->AddSlot()
		.AutoWidth()
		[
			SNew(SButton)
			.ButtonStyle(FAppStyle::Get(), "Button")
			.ToolTipText(LOCTEXT("CopyTip", "Copy everything Input X-Ray knows about this press, to paste in a bug report or a forum post."))
			.OnClicked_Lambda([Weak]()
			{
				if (const FGroupPtr G = Weak.Pin(); G.IsValid() && G->Latest.IsValid())
				{
					FPlatformApplicationMisc::ClipboardCopy(*BuildReport(*G->Latest, G->Count));
				}
				return FReply::Handled();
			})
			[
				SNew(STextBlock).Font(Font()).Text(LOCTEXT("CopyReport", "Copy report"))
			]
		];
	}
	Box->AddSlot()
	.AutoHeight()
	.Padding(0.f, 18.f, 0.f, 0.f)
	[
		Buttons
	];

	return SNew(SBorder)
		.BorderImage(CardBrush)
		.Padding(FMargin(20.f, 18.f))
		[
			Box
		];
}

TSharedRef<SWidget> SInputXRayPanel::MakeFooter(const FInputXRayPress& Press)
{
	TArray<FString> Parts;
	for (const FInputXRayActionTrace& Action : Press.Actions)
	{
		if (!Press.ActionLabel.IsEmpty() && Action.ActionName.EndsWith(Press.ActionLabel) && !Action.TriggerSummary.IsEmpty())
		{
			Parts.Add(FString::Printf(TEXT("Trigger: %s"), *Action.TriggerSummary));
			break;
		}
	}
	Parts.Add(FString::Printf(TEXT("Pawn: %s"), Press.PawnName.IsEmpty() ? TEXT("none") : *Press.PawnName));
	if (Press.bInputEnabled.IsSet())
	{
		Parts.Add(FString::Printf(TEXT("Input enabled: %s"), Press.bInputEnabled.GetValue() ? TEXT("yes") : TEXT("no")));
	}
	return Label(Str(FString::Join(Parts, TEXT("   ·   "))), Grey(), Font(9));
}

// ---------------------------------------------------------------------------------------------------------------------
// Right column

TSharedRef<SWidget> SInputXRayPanel::MakeContexts(const FInputXRayPress& Press)
{
	TSharedRef<SVerticalBox> Box = SNew(SVerticalBox);
	Box->AddSlot()
	.AutoHeight()
	.Padding(0.f, 0.f, 0.f, 10.f)
	[
		SectionTitle(LOCTEXT("ActiveContexts", "ACTIVE MAPPING CONTEXTS"))
	];

	if (Press.Contexts.IsEmpty())
	{
		Box->AddSlot().AutoHeight()[ Label(LOCTEXT("NoContexts", "No controls are turned on for this player."), Grey()) ];
	}
	for (const FInputXRayContextRow& Row : Press.Contexts)
	{
		FString Note = Row.bBlocking ? TEXT("Stopped the key here")
			: Row.bFilteredByInputMode ? TEXT("Off in this mode")
			: Row.bMapsKey ? TEXT("Uses this key")
			: TEXT("");
		const FSoftObjectPath Asset = Row.Asset;
		Box->AddSlot()
		.AutoHeight()
		.Padding(0.f, 0.f, 0.f, 8.f)
		[
			SNew(SButton)
			.ButtonStyle(FAppStyle::Get(), "InvisibleButton")
			.ContentPadding(0.f)
			.ToolTipText(LOCTEXT("OpenContextTip", "Open this mapping context."))
			.IsEnabled(Asset.IsValid())
			.OnClicked_Lambda([Asset]()
			{
				if (GEditor)
				{
					if (UAssetEditorSubsystem* AssetEditors = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>())
					{
						AssetEditors->OpenEditorForAsset(Asset);
					}
				}
				return FReply::Handled();
			})
			[
				SNew(SBorder)
				.BorderImage(Row.bBlocking ? BlockedCardBrush : CardBrush)
				.Padding(FMargin(12.f, 10.f))
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.FillWidth(1.f)
						[
							Label(Str(Row.Name), Row.bBlocking ? Red() : TextColor(), Bold(10))
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.Padding(8.f, 0.f, 0.f, 0.f)
						[
							SNew(STextBlock)
							.Font(Mono())
							.ColorAndOpacity(Grey())
							.Text(FText::Format(LOCTEXT("Priority", "Priority {0}"), FText::AsNumber(Row.Priority)))
						]
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.f, Note.IsEmpty() ? 0.f : 6.f, 0.f, 0.f)
					[
						SNew(STextBlock)
						.Visibility(Note.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible)
						.Font(Font(9))
						.ColorAndOpacity(Row.bBlocking ? Red() : Grey())
						.Text(Str(Note))
					]
				]
			]
		];
	}

	auto AddLine = [&Box](const FText& Title, const FString& Value)
	{
		Box->AddSlot()
		.AutoHeight()
		.Padding(0.f, 18.f, 0.f, 6.f)
		[
			SectionTitle(Title)
		];
		Box->AddSlot()
		.AutoHeight()
		[
			Label(Str(Value))
		];
	};
	AddLine(LOCTEXT("InputMode", "INPUT MODE"), Press.PlayerInputMode.IsEmpty() ? FString(TEXT("Unknown")) : Press.PlayerInputMode);
	AddLine(LOCTEXT("CommonUI", "COMMON UI"), !Press.bCommonUI ? FString(TEXT("Not used"))
		: Press.CommonUIMode.IsEmpty() ? FString(TEXT("In use"))
		: FString::Printf(TEXT("%s mode, mouse capture %s"), *Press.CommonUIMode, *Press.CommonUIMouseCapture));
	return Box;
}

// ---------------------------------------------------------------------------------------------------------------------
// Show details

TSharedRef<SWidget> SInputXRayPanel::MakeTechnicalDetails(const FInputXRayPress& Press)
{
	TSharedRef<SVerticalBox> Box = SNew(SVerticalBox);
	Box->AddSlot().AutoHeight().Padding(0.f, 0.f, 0.f, 8.f)[ SectionTitle(LOCTEXT("EveryStep", "EVERY STEP")) ];

	for (const FInputXRayStep& Step : Press.Steps)
	{
		const bool bBlocked = Step.State == EInputXRayStepState::Blocked;
		const FText ProofTag = Step.State == EInputXRayStepState::Info ? FText::GetEmpty()
			: Step.bProven ? LOCTEXT("Seen", "seen") : LOCTEXT("Deduced", "deduced");
		Box->AddSlot()
		.AutoHeight()
		.Padding(0.f, 3.f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			[
				SNew(SBox)
				.WidthOverride(150.f)
				[
					Label(Str(Step.Name), bBlocked ? Red() : Grey(), bBlocked ? Bold(9) : Font(9))
				]
			]
			+ SHorizontalBox::Slot()
			.FillWidth(1.f)
			[
				Label(Str(Step.Text), Step.State == EInputXRayStepState::NotChecked ? Grey() : TextColor(), Font(9))
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.Padding(10.f, 0.f, 0.f, 0.f)
			[
				SNew(STextBlock)
				.Text(ProofTag)
				.Font(Font(8))
				.ColorAndOpacity(Grey())
				.ToolTipText(Step.bProven
					? LOCTEXT("SeenTip", "Input X-Ray watched this happen.")
					: LOCTEXT("DeducedTip", "Input X-Ray worked this out; it could not watch it happen."))
			]
		];
	}

	if (Press.Actions.Num())
	{
		Box->AddSlot().AutoHeight().Padding(0.f, 14.f, 0.f, 8.f)[ SectionTitle(LOCTEXT("ActionsTitle", "ACTIONS ON THIS KEY")) ];
		for (const FInputXRayActionTrace& Action : Press.Actions)
		{
			TArray<FString> Parts;
			Parts.Add(Action.bMappingLive ? FString(TEXT("Live.")) : FString::Printf(TEXT("Not live: %s"), *Action.MappingProblem));
			if (Action.bMappingLive)
			{
				Parts.Add(FString::Printf(TEXT("Events: %s."), *FInputXRayActionTrace::DescribeEvents(Action.EventsSeen)));
			}
			if (!Action.TriggerSummary.IsEmpty())
			{
				Parts.Add(FString::Printf(TEXT("Triggers: %s."), *Action.TriggerSummary));
			}
			if (!Action.BindingNote.IsEmpty())
			{
				Parts.Add(Action.BindingNote);
			}
			Box->AddSlot()
			.AutoHeight()
			.Padding(0.f, 3.f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				[
					SNew(SBox)
					.WidthOverride(150.f)
					[
						Label(FText::Format(LOCTEXT("ActionIn", "{0}\nin {1} ({2})"), Str(Action.ActionName), Str(Action.ContextName), FText::AsNumber(Action.ContextPriority)), TextColor(), Font(9))
					]
				]
				+ SHorizontalBox::Slot()
				.FillWidth(1.f)
				[
					Label(Str(FString::Join(Parts, TEXT(" "))), TextColor(), Font(9))
				]
			];
		}
	}
	return Box;
}

TSharedRef<ITableRow> SInputXRayPanel::MakeRawRow(FRawPtr Item, const TSharedRef<STableViewBase>& OwnerTable)
{
	const FInputXRayRawKeyEvent& Raw = *Item;
	FString Line = FString::Printf(TEXT("frame %-8llu %-10s %-6s %s"),
		Raw.Frame, *Raw.ClientLabel,
		Raw.bDown ? (Raw.bRepeat ? TEXT("repeat") : TEXT("down")) : TEXT("up"),
		*Raw.Key.GetDisplayName().ToString());
	if (!Raw.Modifiers.IsEmpty())
	{
		Line += FString::Printf(TEXT(" [%s]"), *Raw.Modifiers);
	}
	Line += Raw.bClientHasFocus ? TEXT("  to game") : TEXT("  not to game");
	if (!Raw.FocusedWidget.IsEmpty())
	{
		Line += FString::Printf(TEXT("  (focus: %s)"), *Raw.FocusedWidget);
	}
	return SNew(STableRow<FRawPtr>, OwnerTable)
		.Padding(FMargin(4.f, 1.f))
		[
			SNew(STextBlock)
			.Text(Str(Line))
			.Font(Mono(8))
			.ColorAndOpacity(Raw.bClientHasFocus ? TextColor() : Grey())
		];
}

// ---------------------------------------------------------------------------------------------------------------------
// Helpers

const FInputXRayStep* SInputXRayPanel::FindBlocker(const FInputXRayPress& Press)
{
	for (const FInputXRayStep& Step : Press.Steps)
	{
		if (Step.State == EInputXRayStepState::Blocked)
		{
			return &Step;
		}
	}
	return nullptr;
}

FSoftObjectPath SInputXRayPanel::AssetToOpen(const FInputXRayPress& Press)
{
	if (const FInputXRayStep* Blocker = FindBlocker(Press))
	{
		if (Blocker->Asset.IsValid())
		{
			return Blocker->Asset;
		}
	}
	for (const FInputXRayActionTrace& Action : Press.Actions)
	{
		if (Action.ActionAsset.IsValid() && !Press.ActionLabel.IsEmpty() && Action.ActionName.EndsWith(Press.ActionLabel))
		{
			return Action.ActionAsset;
		}
	}
	return FSoftObjectPath();
}

FString SInputXRayPanel::BuildReport(const FInputXRayPress& Press, int32 Count)
{
	FString Report = TEXT("Input X-Ray report\n");
	Report += FString::Printf(TEXT("%s -> %s (%s), held %s, seen %d time(s)\n"),
		*Press.Key.GetDisplayName().ToString(), Press.ActionLabel.IsEmpty() ? TEXT("no action") : *Press.ActionLabel,
		*Press.ClientLabel, *FormatSeconds(Press.GetHeldSeconds(FPlatformTime::Seconds())), Count);
	Report += FString::Printf(TEXT("Result: %s\n"), *Press.Verdict);
	if (const FInputXRayStep* Blocker = FindBlocker(Press))
	{
		Report += FString::Printf(TEXT("Fix: %s\n"), *Blocker->PlainFix);
	}
	Report += TEXT("\nSteps:\n");
	for (const FInputXRayStep& Step : Press.Steps)
	{
		static const TCHAR* States[] = { TEXT("passed"), TEXT("BLOCKED"), TEXT("info"), TEXT("waiting"), TEXT("not reached") };
		Report += FString::Printf(TEXT("- %s: %s (%s). %s\n"), *Step.Name, States[static_cast<int32>(Step.State)],
			Step.bProven ? TEXT("seen") : TEXT("deduced"), *Step.Text);
	}
	if (Press.Contexts.Num())
	{
		Report += TEXT("\nMapping contexts:\n");
		for (const FInputXRayContextRow& Row : Press.Contexts)
		{
			Report += FString::Printf(TEXT("- %s, priority %d%s\n"), *Row.Name, Row.Priority, Row.bBlocking ? TEXT(", stopped the key") : TEXT(""));
		}
	}
	if (Press.Actions.Num())
	{
		Report += TEXT("\nActions:\n");
		for (const FInputXRayActionTrace& Action : Press.Actions)
		{
			Report += FString::Printf(TEXT("- %s in %s: %s, events %s, triggers %s\n"), *Action.ActionName, *Action.ContextName,
				Action.bMappingLive ? TEXT("live") : *Action.MappingProblem, *FInputXRayActionTrace::DescribeEvents(Action.EventsSeen), *Action.TriggerSummary);
		}
	}
	Report += FString::Printf(TEXT("\nPlayer controller: %s. Pawn: %s. Input mode: %s.\n"),
		*Press.PlayerControllerName, Press.PawnName.IsEmpty() ? TEXT("none") : *Press.PawnName,
		Press.PlayerInputMode.IsEmpty() ? TEXT("unknown") : *Press.PlayerInputMode);
	return Report;
}

#undef LOCTEXT_NAMESPACE
