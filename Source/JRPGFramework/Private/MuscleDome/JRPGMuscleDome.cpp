#include "MuscleDome/JRPGMuscleDome.h"
#include "Arts/ArtsData.h"
#include "Arts/JRPGArtSequence.h"
#include "Audio/AudioSubsystem.h"
#include "Battle/BattleSubsystem.h"
#include "Battle/EnemyData.h"
#include "Battle/JRPGBattleArena.h"
#include "Battle/JRPGBattleSceneSubsystem.h"
#include "Battle/JRPGBattleWaves.h"
#include "Components/BillboardComponent.h"
#include "Components/MeshComponent.h"
#include "Core/CoreSubsystem.h"
#include "Dom/JsonObject.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/GameUserSettings.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Misc/FileHelper.h"
#include "MuscleDome/JRPGMuscleDomeDiary.h"
#include "MuscleDome/JRPGMuscleDomeOnline.h"
#include "VFX/JRPGVFXSubsystem.h"
#include "Party/PartySubsystem.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Sound/SoundBase.h"
#include "TimerManager.h"
#include "UI/WebUIScripting.h"
#include "UI/WebUISubsystem.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	// Os tetos que a corrida pode subir (a AGL nunca: é o máximo de art blocks)
	const TCHAR* const RaisedStats[] = { TEXT("HP"), TEXT("MP"), TEXT("ATK"), TEXT("UDF"), TEXT("LDF"), TEXT("SPD"), TEXT("INT") };
	constexpr int32 RaisedHPCap = 99999;
	constexpr int32 RaisedStatCap = 9999;

	// O reforço do curso entra nestes (o MP e o INT não: sem magia no Muscle Dome)
	const TCHAR* const BonusStats[] = { TEXT("HP"), TEXT("ATK"), TEXT("UDF"), TEXT("LDF"), TEXT("SPD") };

	// O HP que o round vencido devolve (o original, FUN_801D1184): [8, 12, 4, 2][resultado] — o que escolhe o índice ainda
	// não foi achado no RE; vale o 0 (a vitória comum), como no simulador da parte 7
	constexpr int32 OutcomePercent = 8;

	// Quantas vezes (de 0,25 s) uma tela espera a UI poder abrir: a luta fechando a seção dela
	constexpr int32 MaxScreenRetries = 40;

	// Os rounds de um curso (as falas do narrador vão até aqui) e o maior reforço que um pacote do servidor pode ter
	constexpr int32 MaxCourseRounds = 16;
	constexpr int32 MaxCourseBonus = 500;
	// Quantos rounds do Infinity o servidor aceita (e sorteia)
	constexpr int32 MaxOnlineInfinityRounds = 100;
	// O texto dos termos (terms_* em src/lang/muscledome.*.js). Mudou o que ele diz: some 1, e todos respondem de novo
	constexpr int32 TermsVersion = 1;
	// A câmera assenta antes do preaquecimento dos efeitos, e o menu abre depois dele
	constexpr float WarmUpDelay = 0.05f;
	constexpr float WarmUpSeconds = 1.2f;
	// Quantas corridas esperam conexão
	constexpr int32 MaxPending = 20;

	FString Lower(FName Key)
	{
		return Key.ToString().ToLower();
	}

	FString CourseKindToJS(EJRPGMuscleDomeCourseKind Kind)
	{
		switch (Kind)
		{
		case EJRPGMuscleDomeCourseKind::Boss:     return TEXT("boss");
		case EJRPGMuscleDomeCourseKind::Infinity: return TEXT("infinity");
		default:                                return TEXT("");
		}
	}

	// Um índice que veio do JS: só dígitos (regra 22 — nada do JS é confiado)
	bool ParseIndex(const FString& Text, int32& Out)
	{
		if (Text.IsEmpty() || Text.Len() > 4 || !Text.IsNumeric() || Text.Contains(TEXT(".")) || Text.StartsWith(TEXT("-")))
		{
			return false;
		}
		Out = FCString::Atoi(*Text);
		return true;
	}

	FJRPGMuscleDomeCourse MakeCourse(const TCHAR* Key, EJRPGMuscleDomeCourseKind Kind, int32 Stars, const TCHAR* Waves,
		int32 ScoreMultiplier)
	{
		FJRPGMuscleDomeCourse Course;
		Course.Key = Key;
		Course.Kind = Kind;
		Course.Stars = Stars;
		Course.WavesFile = Waves;
		Course.ScoreMultiplier = ScoreMultiplier;
		return Course;
	}

	void SetLevels(FJRPGMuscleDomeCourse& Course, const TCHAR* Fighter, TArray<int32> Rounds)
	{
		Course.RoundLevels.Add(Fighter).Rounds = MoveTemp(Rounds);
	}

	void SetPar(FJRPGMuscleDomeCourse& Course, const TCHAR* Fighter, TArray<int32> Turns)
	{
		Course.Par.Add(Fighter).Turns = MoveTemp(Turns);
	}
}

#if !UE_BUILD_SHIPPING
static FAutoConsoleCommandWithWorldAndArgs GMuscleDomeWinCommand(
	TEXT("JRPG.MuscleDome.Win"),
	TEXT("Vence o curso sem lutar e abre a tela final (nome e envio): JRPG.MuscleDome.Win [curso] [lutador], ex.: JRPG.MuscleDome.Win master Noa"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		if (AJRPGMuscleDome* Dome = Cast<AJRPGMuscleDome>(UGameplayStatics::GetActorOfClass(World, AJRPGMuscleDome::StaticClass())))
		{
			Dome->SimulateWin(Args.Num() > 0 ? FName(*Args[0]) : FName(TEXT("beginner")), Args.Num() > 1 ? FName(*Args[1]) : FName(TEXT("Vahn")));
		}
	}));
#endif

AJRPGMuscleDome::AJRPGMuscleDome()
{
	PrimaryActorTick.bCanEverTick = false;

	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
#if WITH_EDITORONLY_DATA
	EditorIcon = CreateEditorOnlyDefaultSubobject<UBillboardComponent>(TEXT("EditorIcon"));
	if (EditorIcon)
	{
		static ConstructorHelpers::FObjectFinderOptional<UTexture2D> Icon(TEXT("/Engine/EditorResources/S_Trigger.S_Trigger"));
		EditorIcon->Sprite = Icon.Get();
		EditorIcon->SetupAttachment(GetRootComponent());
		EditorIcon->SetHiddenInGame(true);
		EditorIcon->bIsScreenSizeScaled = true;
	}
#endif

	Fighters = { TEXT("Vahn"), TEXT("Noa"), TEXT("Gala") };

	// Os levels de cada round e os reforços da parte 7 (Extras/muscle_dome_sim.py, o COURSE_SETUP de lá) e a pontuação
	// própria: o multiplicador do curso e o par de turnos de cada round (muscle_dome_sim.py --par; o PAR de lá)
	using EKind = EJRPGMuscleDomeCourseKind;
	FJRPGMuscleDomeCourse& Beginner = Courses.Add_GetRef(MakeCourse(TEXT("beginner"), EKind::Plain, 1, TEXT("Data/Waves/md_beginner.json"),
		1));
	SetLevels(Beginner, TEXT("Vahn"), { 2, 3, 5, 17, 22, 30, 31, 45 });
	SetLevels(Beginner, TEXT("Noa"), { 1, 3, 5, 19, 22, 31, 30, 42 });
	SetLevels(Beginner, TEXT("Gala"), { 3, 4, 3, 18, 22, 30, 31, 43 });
	SetPar(Beginner, TEXT("Vahn"), { 2, 2, 2, 5, 3, 7, 2, 7 });
	SetPar(Beginner, TEXT("Noa"), { 2, 2, 2, 3, 2, 5, 2, 6 });
	SetPar(Beginner, TEXT("Gala"), { 3, 4, 6, 3, 3, 7, 2, 7 });

	FJRPGMuscleDomeCourse& Expert = Courses.Add_GetRef(MakeCourse(TEXT("expert"), EKind::Plain, 2, TEXT("Data/Waves/md_expert.json"),
		2));
	SetLevels(Expert, TEXT("Vahn"), { 2, 27, 44, 44, 45, 24, 33, 45 });
	SetLevels(Expert, TEXT("Noa"), { 1, 19, 47, 47, 47, 23, 31, 48 });
	SetLevels(Expert, TEXT("Gala"), { 3, 24, 42, 42, 42, 22, 32, 43 });
	SetPar(Expert, TEXT("Vahn"), { 2, 2, 4, 3, 2, 2, 2, 7 });
	SetPar(Expert, TEXT("Noa"), { 2, 2, 3, 2, 2, 2, 2, 5 });
	SetPar(Expert, TEXT("Gala"), { 4, 2, 3, 3, 2, 2, 2, 7 });

	FJRPGMuscleDomeCourse& Master = Courses.Add_GetRef(MakeCourse(TEXT("master"), EKind::Plain, 3, TEXT("Data/Waves/md_master.json"),
		4));
	Master.bRaiseStatCaps = true;
	SetLevels(Master, TEXT("Vahn"), { 45, 27, 50, 20, 54, 57, 66, 74, 77, 82, 90, 132, 146 });
	SetLevels(Master, TEXT("Noa"), { 45, 25, 51, 19, 55, 59, 72, 88, 91, 97, 106, 152, 187 });
	SetLevels(Master, TEXT("Gala"), { 44, 27, 49, 20, 53, 56, 64, 75, 78, 81, 87, 124, 136 });
	SetPar(Master, TEXT("Vahn"), { 2, 3, 3, 3, 2, 2, 4, 6, 3, 5, 4, 6, 7 });
	SetPar(Master, TEXT("Noa"), { 2, 3, 2, 3, 2, 2, 4, 6, 3, 4, 4, 6, 7 });
	SetPar(Master, TEXT("Gala"), { 2, 3, 3, 3, 2, 2, 4, 5, 3, 4, 3, 6, 7 });

	FJRPGMuscleDomeCourse& Boss = Courses.Add_GetRef(MakeCourse(TEXT("boss"), EKind::Boss, 0, TEXT("Data/Waves/md_boss.json"),
		8));
	Boss.bRaiseStatCaps = true;
	Boss.Bonus.Add(TEXT("Vahn"), 80);
	Boss.Bonus.Add(TEXT("Noa"), 95);
	Boss.Bonus.Add(TEXT("Gala"), 65);
	SetLevels(Boss, TEXT("Vahn"), { 10, 14, 28, 34, 42, 50, 56, 60, 61, 62, 64, 90, 130, 185, 278 });
	SetLevels(Boss, TEXT("Noa"), { 10, 13, 26, 31, 40, 48, 54, 58, 59, 60, 62, 86, 135, 195, 287 });
	SetLevels(Boss, TEXT("Gala"), { 10, 16, 28, 34, 44, 52, 57, 61, 62, 63, 65, 92, 135, 190, 283 });
	SetPar(Boss, TEXT("Vahn"), { 4, 3, 4, 3, 3, 3, 3, 4, 2, 2, 2, 3, 3, 4, 5 });
	SetPar(Boss, TEXT("Noa"), { 3, 2, 4, 2, 3, 3, 3, 4, 2, 2, 2, 4, 4, 3, 5 });
	SetPar(Boss, TEXT("Gala"), { 4, 3, 4, 3, 3, 3, 4, 4, 2, 2, 2, 3, 3, 4, 5 });

	// O Infinity: os levels e os pares vêm do arquivo do sorteio, round a round (AddInfinityRound)
	FJRPGMuscleDomeCourse& Infinity = Courses.Add_GetRef(MakeCourse(TEXT("infinity"), EKind::Infinity, 0, TEXT("Data/Waves/md_infinity.json"), 4));
	Infinity.bRaiseStatCaps = true;

	HitCap.Add(TEXT("Vahn"), 14);
	HitCap.Add(TEXT("Noa"), 18);
	HitCap.Add(TEXT("Gala"), 14);
}

// ---------------------------------------------------------------------------------------------
// Ciclo de vida
// ---------------------------------------------------------------------------------------------

void AJRPGMuscleDome::BeginPlay()
{
	Super::BeginPlay();
	FJRPGMuscleDomeDiary::Get().Start(OnlineVersion);

	if (RankingSecret.IsEmpty())
	{
		MD_LOG(Warning, TEXT("MuscleDome: RankingSecret vazio — o ranking é assinado só com a chave pública do plugin. ")
			TEXT("Defina um segredo no ator, no mapa do jogo."));
	}
	LoadSave();
	StartOnline();

	// As lutas: o Waves do mapa, ou um nosso (sem começar sozinho)
	if (!Waves)
	{
		AJRPGBattleWaves* Spawned = GetWorld()->SpawnActorDeferred<AJRPGBattleWaves>(AJRPGBattleWaves::StaticClass(), GetActorTransform(), this);
		if (Spawned)
		{
			Spawned->bAutoStart = false;
			Spawned->Arena = Arena;
			Spawned->BattleMusic = BattleMusic;
			Spawned->FinishSpawning(GetActorTransform());
			OwnWaves = Spawned;
		}
	}
	else if (Waves->bAutoStart)
	{
		MD_LOG(Warning, TEXT("MuscleDome: o Waves %s está com bAutoStart — ele vai rodar as ondas dele sozinho. Desligue."), *Waves->GetName());
	}

	UGameInstance* GI = GetGameInstance();
	if (UBattleSubsystem* Battle = GI ? GI->GetSubsystem<UBattleSubsystem>() : nullptr)
	{
		Battle->OnBattleEnded.AddDynamic(this, &AJRPGMuscleDome::HandleBattleEnded);
	}
	if (UWebUISubsystem* WebUI = GI ? GI->GetSubsystem<UWebUISubsystem>() : nullptr)
	{
		UIActionHandle = WebUI->OnMuscleDomeAction.AddUObject(this, &AJRPGMuscleDome::HandleUIAction);
	}
	if (UJRPGBattleSceneSubsystem* Scene = GetWorld()->GetSubsystem<UJRPGBattleSceneSubsystem>())
	{
		Scene->OnFieldShown.AddDynamic(this, &AJRPGMuscleDome::HandleFieldShown);
	}
	// A malha da parede só aparece com a UI nela
	if (WallScreen)
	{
		WallScreen->SetActorHiddenInGame(true);
	}

	// Os efeitos tocam uma vez atrás da parede: sem isto o primeiro de cada um travava a luta (carregar e compilar o shader)
	FTimerHandle WarmTimer;
	GetWorldTimerManager().SetTimer(WarmTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
	{
		if (UJRPGVFXSubsystem* VFX = UJRPGVFXSubsystem::Get(this))
		{
			VFX->WarmUp(WarmUpSeconds);
		}
	}), WarmUpDelay, false);

	if (bOpenOnBeginPlay)
	{
		FTimerHandle OpenTimer;
		GetWorldTimerManager().SetTimer(OpenTimer, FTimerDelegate::CreateWeakLambda(this, [this]() { OpenMenu(true); }),
			FMath::Max(OpenDelay, WarmUpDelay + WarmUpSeconds + 0.1f), false);
	}
}

void AJRPGMuscleDome::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// Saindo no meio de uma corrida: a party da história e os tetos voltam
	if (bRunActive)
	{
		EndRun();
	}
	if (EditorQuality.IsSet())
	{
		Scalability::SetQualityLevels(EditorQuality.GetValue());
		EditorQuality.Reset();
	}
	FJRPGMuscleDomeDiary::Get().Finish();
	// O shell (do GameInstance) volta a desenhar na tela
	SetUIOnWall(false);
	GetWorldTimerManager().ClearAllTimersForObject(this);
	if (UJRPGBattleSceneSubsystem* Scene = GetWorld() ? GetWorld()->GetSubsystem<UJRPGBattleSceneSubsystem>() : nullptr)
	{
		Scene->OnFieldShown.RemoveDynamic(this, &AJRPGMuscleDome::HandleFieldShown);
	}
	if (const UGameInstance* GI = GetGameInstance())
	{
		if (UBattleSubsystem* Battle = GI->GetSubsystem<UBattleSubsystem>())
		{
			Battle->OnBattleEnded.RemoveDynamic(this, &AJRPGMuscleDome::HandleBattleEnded);
		}
		if (UWebUISubsystem* WebUI = GI->GetSubsystem<UWebUISubsystem>())
		{
			WebUI->OnMuscleDomeAction.Remove(UIActionHandle);
		}
	}
	Super::EndPlay(EndPlayReason);
}

// ---------------------------------------------------------------------------------------------
// Menu e ações da UI
// ---------------------------------------------------------------------------------------------

void AJRPGMuscleDome::OpenMenu(bool bWithIntro)
{
	if (bRunActive)
	{
		MD_LOG(Warning, TEXT("MuscleDome: OpenMenu ignorado — há uma corrida em andamento."));
		return;
	}
	Phase = EPhase::Menu;
	SetUIOnWall(true);
	ShowScreen(FString::Printf(TEXT("open(%s)"), *BuildOpenPayloadJS(bWithIntro)));
}

void AJRPGMuscleDome::HandleUIAction(const FString& Action, const FString& A, const FString& B)
{
	int32 N = -1;
	if (Action == TEXT("menu_shown"))
	{
		// As placas entrando: depois do Welcome, ou na volta de uma corrida. A mesma música já tocando não recomeça
		UAudioSubsystem* Audio = GetGameInstance() ? GetGameInstance()->GetSubsystem<UAudioSubsystem>() : nullptr;
		if (Phase == EPhase::Menu && Audio && !MenuMusic.IsNull())
		{
			Audio->PlayBGM(MenuMusic.LoadSynchronous(), false);
		}
	}
	else if (Action == TEXT("language"))
	{
		SaveLanguage(A);
	}
	else if (Action == TEXT("setting"))
	{
		if (Phase == EPhase::Menu)
		{
			ApplySetting(A, B);
		}
	}
	else if (Action == TEXT("start"))
	{
		int32 FighterIndex = -1;
		if (Phase == EPhase::Menu && ParseIndex(A, N) && ParseIndex(B, FighterIndex) && Courses.IsValidIndex(N) && Fighters.IsValidIndex(FighterIndex))
		{
			OpenRun(N, FighterIndex, true);
		}
		else
		{
			MD_LOG(Warning, TEXT("MuscleDome: 'start' %s %s recusado (fase %d)."), *A, *B, static_cast<int32>(Phase));
			// A UI espera o cartão do round: devolve as placas
			if (!bRunActive && Phase != EPhase::Starting)
			{
				Phase = EPhase::Menu;
				ShowScreen(TEXT("menu()"));
			}
		}
	}
	else if (Action == TEXT("online"))
	{
		if (Phase == EPhase::Menu && ParseIndex(A, N) && N <= 2)
		{
			SetOnlineMode(N);
		}
	}
	else if (Action == TEXT("ranks"))
	{
		if (Phase == EPhase::Menu)
		{
			FetchRanks(A);
		}
	}
	else if (Action == TEXT("feedback"))
	{
		if (Phase == EPhase::Menu)
		{
			SendFeedback(A, B);
		}
	}
	else if (Action == TEXT("register"))
	{
		if (Phase == EPhase::Result && !RunTicket.IsEmpty())
		{
			RegisterRun(A);
		}
	}
	else if (Action == TEXT("round_done"))
	{
		if (Phase == EPhase::RoundCard && ParseIndex(A, N) && N == Round)
		{
			StartFight();
		}
	}
	else if (Action == TEXT("tally_done"))
	{
		if (Phase == EPhase::Tally && ParseIndex(A, N) && N == Round)
		{
			NextRoundOrClear();
		}
	}
	else if (Action == TEXT("clear_done") || Action == TEXT("gameover_done"))
	{
		const bool bClear = Action == TEXT("clear_done");
		if (Phase == EPhase::Result && bCleared == bClear)
		{
			EndRun();
			Phase = EPhase::Menu;
			ShowScreen(FString::Printf(TEXT("setRanks(%s); JRPGMuscleDome.menu()"), *BuildRanksJS()));
		}
	}
	else
	{
		MD_LOG(Warning, TEXT("MuscleDome: ação '%s' desconhecida."), *Action);
	}
}

// ---------------------------------------------------------------------------------------------
// A corrida
// ---------------------------------------------------------------------------------------------

bool AJRPGMuscleDome::StartRun(int32 InCourseIndex, int32 FighterIndex)
{
	UGameInstance* GI = GetGameInstance();
	UPartySubsystem* Party = GI ? GI->GetSubsystem<UPartySubsystem>() : nullptr;
	UCoreSubsystem* Core = GI ? GI->GetSubsystem<UCoreSubsystem>() : nullptr;
	const UBattleSubsystem* Battle = GI ? GI->GetSubsystem<UBattleSubsystem>() : nullptr;
	AJRPGBattleWaves* W = GetWaves();
	if (!Party || !Core || !Battle || !W || Battle->IsInBattle() || !Courses.IsValidIndex(InCourseIndex) || !Fighters.IsValidIndex(FighterIndex))
	{
		return false;
	}
	RunCourse = Courses[InCourseIndex];
	Fighter = Fighters[FighterIndex];
	const bool bInfinity = RunCourse.Kind == EJRPGMuscleDomeCourseKind::Infinity;

	// As lutas do curso; as do Infinity são sorteadas uma a uma
	FString Error, Json;
	W->WavesFile.Reset();
	W->Waves.Reset();
	if (!LoadCourseJson(RunCourse, Json))
	{
		Error = FString::Printf(TEXT("não achei %s"), *RunCourse.WavesFile);
	}
	if (!Error.IsEmpty() || (bInfinity ? !LoadInfinity(Json, Fighter, Error) : !W->LoadWavesFromJson(Json, Error)))
	{
		MD_LOG(Error, TEXT("MuscleDome: as lutas do curso '%s' não carregaram: %s"), *RunCourse.Key.ToString(), *Error);
		return false;
	}
	if (bInfinity)
	{
		AddInfinityRound();
	}

	// O que volta no fim da corrida
	SavedRoster = Party->GetPartyStateForSave();
	SavedMaxLevel = Core->GetMaxLevel();
	SavedStatCaps.Reset();
	for (const TCHAR* Stat : RaisedStats)
	{
		SavedStatCaps.Add(Stat, Core->GetStatCap(Stat));
	}
	bRunActive = true;

	if (!BuildFighter(RunCourse, Fighter))
	{
		MD_LOG(Error, TEXT("MuscleDome: não deu para montar o lutador %s."), *Fighter.ToString());
		EndRun();
		return false;
	}

	W->Party = { Fighter };
	W->bNoRewards = true;
	CourseIndex = InCourseIndex;
	Round = 1;
	Rounds = bInfinity ? MAX_int32 : W->Waves.Num();
	Total = 0;
	LastFightHP = 0;
	LastFightMaxHP = 0;
	RunFightSeconds = 0.0;
	RunMaxHit = 0;
	RunFacts.Reset();
	bCleared = false;
	Phase = EPhase::RoundCard;
	MD_LOG(Log, TEXT("MuscleDome: curso %s com %s (%s rounds)."), *RunCourse.Key.ToString(), *Fighter.ToString(),
		bInfinity ? TEXT("sem fim de") : *FString::FromInt(Rounds));
	if (!bSimulating)
	{
		PreloadRound();
		ShowScreen(FString::Printf(TEXT("roundCard(%d)"), Round));
	}
	return true;
}

bool AJRPGMuscleDome::BuildFighter(const FJRPGMuscleDomeCourse& Course, FName Key)
{
	UGameInstance* GI = GetGameInstance();
	UPartySubsystem* Party = GI ? GI->GetSubsystem<UPartySubsystem>() : nullptr;
	UCoreSubsystem* Core = GI ? GI->GetSubsystem<UCoreSubsystem>() : nullptr;
	if (!Party || !Core)
	{
		return false;
	}

	// Os tetos primeiro: os atributos são presos a eles
	if (Course.bRaiseStatCaps)
	{
		for (const TCHAR* Stat : RaisedStats)
		{
			Core->SetStatCap(Stat, FCString::Strcmp(Stat, TEXT("HP")) == 0 ? RaisedHPCap : RaisedStatCap);
		}
	}

	// Sozinho na party, do zero: os atributos do DT_Characters, sem equipamento, cheio, e a subida até o level do round 1
	Party->ResetParty();
	return Party->RecruitCharacter(Key) && SetFighterForRound(Course, Key, 1);
}

bool AJRPGMuscleDome::SetFighterForRound(const FJRPGMuscleDomeCourse& Course, FName Key, int32 InRound)
{
	UGameInstance* GI = GetGameInstance();
	UPartySubsystem* Party = GI ? GI->GetSubsystem<UPartySubsystem>() : nullptr;
	UCoreSubsystem* Core = GI ? GI->GetSubsystem<UCoreSubsystem>() : nullptr;
	FJRPGPartyMember Before;
	if (!Party || !Core || !Party->GetMember(Key, Before))
	{
		return false;
	}

	const FJRPGMuscleDomeLevels* Levels = Course.RoundLevels.Find(Key);
	const int32 Wanted = Levels && Levels->Rounds.Num() > 0 ? Levels->Rounds[FMath::Clamp(InRound - 1, 0, Levels->Rounds.Num() - 1)] : 1;
	const int32 Level = FMath::Clamp(Wanted, 1, UCoreSubsystem::AbsoluteMaxLevel);
	if (InRound > 1 && Level == Before.Level)
	{
		return true;
	}
	if (Level > Core->GetMaxLevel())
	{
		Core->SetMaxLevel(Level);
	}
	// Pelo level 1: refaz os atributos do DT_Characters, para o reforço não entrar em cima do reforço do round anterior
	if (!Party->SetMemberLevel(Key, 1) || !Party->SetMemberLevel(Key, Level))
	{
		return false;
	}

	const int32 Bonus = Course.Bonus.FindRef(Key);
	if (Bonus > 0)
	{
		FJRPGPartyMember Member;
		Party->GetMember(Key, Member);
		// Na ordem de BonusStats
		const int32 Base[] = { Member.MaxHP, Member.ATK, Member.UDF, Member.LDF, Member.SPD };
		for (int32 i = 0; i < UE_ARRAY_COUNT(BonusStats); ++i)
		{
			const int64 Value = static_cast<int64>(Base[i]) * (100 + Bonus) / 100;
			Party->SetMemberStat(Key, BonusStats[i], static_cast<int32>(FMath::Min<int64>(Value, MAX_int32)));
		}
	}

	FJRPGPartyMember* Member = Party->FindMemberForWrite(Key);
	if (!Member)
	{
		return false;
	}
	// Todas as Arts dele (a parte 7 balanceou assim) e o Ra-Seru. No round 1 ele vem do recrutamento: cheio, sem AP e sem condições
	Member->LearnedArts = UJRPGArtSequenceLibrary::HeroArts(Key, false);
	Member->RaSeruLevel = FMath::Max(RaSeruLevel, 0);
	Member->Conditions = Before.Conditions;
	Member->AP = Before.AP;
	auto SameShare = [](int32 Value, int32 OldMax, int32 NewMax)
	{
		return OldMax > 0 ? static_cast<int32>(static_cast<int64>(Value) * NewMax / OldMax) : NewMax;
	};
	Member->HP = FMath::Clamp(SameShare(Before.HP, Before.MaxHP, Member->MaxHP), 1, Member->MaxHP);
	Member->MP = FMath::Clamp(SameShare(Before.MP, Before.MaxMP, Member->MaxMP), 0, Member->MaxMP);
	Party->NotifyMemberChanged();

	MD_LOG(Log, TEXT("MuscleDome: round %d, %s no level %d, +%d%% (HP %d, ATK %d, UDF %d, LDF %d, SPD %d), %d Arts."),
		InRound, *Key.ToString(), Member->Level, Bonus, Member->MaxHP, Member->ATK, Member->UDF, Member->LDF, Member->SPD, Member->LearnedArts.Num());
	return true;
}

void AJRPGMuscleDome::StartFight()
{
	AJRPGBattleWaves* W = GetWaves();
	const UGameInstance* GI = GetGameInstance();
	const UPartySubsystem* Party = GI ? GI->GetSubsystem<UPartySubsystem>() : nullptr;
	FJRPGPartyMember Member;
	HPBeforeFight = Party && Party->GetMember(Fighter, Member) ? Member.HP : 0;
	// O relógio do jogo (sem pausa nem dilatação): um speedhack acelera o jogo e este relógio junto, então a luta conta
	// o mesmo tempo de jogo; ver MUSCLE_DOME.md, "Cheats"
	FightStartTime = GetWorld()->GetRealTimeSeconds();
	// Sem MenuCamera, a vista de agora (a parede) é a que volta depois da luta
	if (!MenuCamera)
	{
		const APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0);
		ViewBeforeFight = PC ? PC->GetViewTarget() : nullptr;
	}
	// A luta usa a UI na tela (o HUD da batalha); ela volta para a parede quando a cena da luta sai (HandleFieldShown)
	SetUIOnWall(false);
	// A música do menu acaba aqui, antes de a luta guardar a que toca: assim ela não volta entre os rounds
	if (UAudioSubsystem* Audio = GI ? GI->GetSubsystem<UAudioSubsystem>() : nullptr)
	{
		Audio->StopBGM();
	}
	bFieldBack = false;
	if (W && W->StartWave(Round - 1))
	{
		Phase = EPhase::Fighting;
		return;
	}
	SetUIOnWall(true);
	// A luta não começou: a corrida termina como derrota (nada vai para o ranking)
	MD_LOG(Error, TEXT("MuscleDome: a luta do round %d não começou."), Round);
	Phase = EPhase::Result;
	bCleared = false;
	ShowScreen(EndInDefeatJS());
}

FString AJRPGMuscleDome::EndInDefeatJS()
{
	if (!IsInfinityRun())
	{
		return TEXT("gameOver()");
	}
	RecordRank();
	return FString::Printf(TEXT("gameOver({rounds:%d,total:%d%s})"), Round - 1, Total, *OnlineEndJS());
}

// ---------------------------------------------------------------------------------------------
// O Infinity
// ---------------------------------------------------------------------------------------------

bool AJRPGMuscleDome::LoadInfinity(const FString& Json, FName Key, FString& OutError)
{
	InfinityRules = FInfinityRules();
	InfinityEnemies.Reset();
	InfinityBosses.Reset();

	TSharedPtr<FJsonObject> Root;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root.IsValid())
	{
		OutError = TEXT("o JSON do Infinity é inválido");
		return false;
	}

	const FString Hero = Lower(Key);
	const TSharedPtr<FJsonObject>* RulesObject = nullptr;
	if (Root->TryGetObjectField(TEXT("rules"), RulesObject))
	{
		// Faltando, vale o padrão da struct; fora da faixa, é preso a ela
		auto Rule = [RulesObject](const TCHAR* Name, int32& Value, int32 Min, int32 Max)
		{
			(*RulesObject)->TryGetNumberField(Name, Value);
			Value = FMath::Clamp(Value, Min, Max);
		};
		Rule(TEXT("bossEvery"), InfinityRules.BossEvery, 2, 1000);
		Rule(TEXT("slackDrop"), InfinityRules.SlackDrop, 0, 100);
		Rule(TEXT("minSlack"), InfinityRules.MinSlack, 1, 1000);
		Rule(TEXT("heal"), InfinityRules.Heal, 0, 100);
		Rule(TEXT("bossHeal"), InfinityRules.BossHeal, 0, 100);
		Rule(TEXT("ladderRounds"), InfinityRules.LadderRounds, 1, 1000);
		Rule(TEXT("ladderTop"), InfinityRules.LadderTop, 1, UCoreSubsystem::AbsoluteMaxLevel);
		Rule(TEXT("window"), InfinityRules.Window, 0, UCoreSubsystem::AbsoluteMaxLevel);
		Rule(TEXT("noRepeat"), InfinityRules.NoRepeat, 0, 1000);
		const TSharedPtr<FJsonObject>* SlackObject = nullptr;
		if ((*RulesObject)->TryGetObjectField(TEXT("slack"), SlackObject))
		{
			(*SlackObject)->TryGetNumberField(Hero, InfinityRules.Slack);
			InfinityRules.Slack = FMath::Clamp(InfinityRules.Slack, 1, 1000);
		}
	}

	// Cada linha: a key do DT_Enemies e, por lutador, [level justo, level máximo, par]. Linha ruim fica fora do sorteio
	auto ReadFoes = [&Root, &Hero](const TCHAR* Field, TArray<FInfinityFoe>& Out)
	{
		const TArray<TSharedPtr<FJsonValue>>* Rows = nullptr;
		if (!Root->TryGetArrayField(Field, Rows))
		{
			return;
		}
		for (const TSharedPtr<FJsonValue>& Value : *Rows)
		{
			const TSharedPtr<FJsonObject> Row = Value.IsValid() ? Value->AsObject() : nullptr;
			const TArray<TSharedPtr<FJsonValue>>* Numbers = nullptr;
			FString EnemyKey;
			FJRPGEnemyData Data;
			if (!Row.IsValid() || !Row->TryGetStringField(TEXT("key"), EnemyKey) || !Row->TryGetArrayField(Hero, Numbers) || Numbers->Num() < 3
				|| !UJRPGEncounterLibrary::GetEnemyData(FName(*EnemyKey), Data))
			{
				MD_LOG(Warning, TEXT("MuscleDome: Infinity sem '%s' (linha incompleta ou inimigo fora do DT_Enemies)."), *EnemyKey);
				continue;
			}
			auto Number = [Numbers](int32 Index) { return FMath::Clamp(static_cast<int32>((*Numbers)[Index]->AsNumber()), 1, UCoreSubsystem::AbsoluteMaxLevel); };
			FInfinityFoe& Foe = Out.AddDefaulted_GetRef();
			Foe.Key = FName(*EnemyKey);
			Foe.Level = Number(0);
			Foe.MaxLevel = Number(1);
			Foe.Par = Number(2);
		}
	};
	ReadFoes(TEXT("enemies"), InfinityEnemies);
	ReadFoes(TEXT("bosses"), InfinityBosses);
	if (InfinityEnemies.Num() == 0 || InfinityBosses.Num() == 0)
	{
		OutError = FString::Printf(TEXT("o Infinity não tem inimigos ou chefes para %s"), *Hero);
		return false;
	}
	// A sequência do servidor só serve inteira: com um inimigo que este jogo não tem, a corrida fica no ranking local
	for (const FName& Enemy : RunEnemies)
	{
		auto IsIt = [Enemy](const FInfinityFoe& Foe) { return Foe.Key == Enemy; };
		if (!InfinityEnemies.ContainsByPredicate(IsIt) && !InfinityBosses.ContainsByPredicate(IsIt))
		{
			MD_LOG(Warning, TEXT("MuscleDome: o servidor sorteou '%s', que não está no Infinity deste jogo."), *Enemy.ToString());
			RunTicket.Reset();
			RunEnemies.Reset();
			break;
		}
	}
	return true;
}

// O espelho de Extras/muscle_dome_sim.py (infinity_pick e infinity_level): mudou lá, muda aqui
void AJRPGMuscleDome::AddInfinityRound()
{
	AJRPGBattleWaves* W = GetWaves();
	if (!W || InfinityEnemies.Num() == 0 || InfinityBosses.Num() == 0)
	{
		return;
	}
	const int32 NewRound = W->Waves.Num() + 1;
	FInfinityFoe Foe;
	if (RunEnemies.IsValidIndex(NewRound - 1))
	{
		// O servidor sorteou esta corrida (com as mesmas regras): o jogo só segue a lista
		auto IsIt = [Enemy = RunEnemies[NewRound - 1]](const FInfinityFoe& Candidate) { return Candidate.Key == Enemy; };
		const FInfinityFoe* Drawn = InfinityEnemies.FindByPredicate(IsIt);
		Foe = Drawn ? *Drawn : *InfinityBosses.FindByPredicate(IsIt);
	}
	else if (NewRound % InfinityRules.BossEvery == 0)
	{
		// Os chefes na ordem da lista; acabou a lista, um da metade mais forte
		const int32 Index = NewRound / InfinityRules.BossEvery - 1;
		Foe = InfinityBosses[InfinityBosses.IsValidIndex(Index) ? Index : FMath::RandRange(InfinityBosses.Num() / 2, InfinityBosses.Num() - 1)];
	}
	else
	{
		// Um inimigo de level justo perto do level deste round, que não esteja entre os últimos
		TSet<FName> Recent;
		for (int32 i = FMath::Max(W->Waves.Num() - InfinityRules.NoRepeat, 0); i < W->Waves.Num(); ++i)
		{
			Recent.Add(W->Waves[i].Encounter.Enemies[0].EnemyKey);
		}
		const float Want = FMath::Min(static_cast<float>(InfinityRules.LadderTop),
			1.0f + NewRound * (InfinityRules.LadderTop - 1) / static_cast<float>(InfinityRules.LadderRounds));
		TArray<const FInfinityFoe*> Near;
		const FInfinityFoe* Closest = &InfinityEnemies[0];
		float ClosestDistance = TNumericLimits<float>::Max();
		for (const FInfinityFoe& Candidate : InfinityEnemies)
		{
			if (Recent.Contains(Candidate.Key))
			{
				continue;
			}
			const float Distance = FMath::Abs(Candidate.Level - Want);
			if (Distance <= InfinityRules.Window)
			{
				Near.Add(&Candidate);
			}
			if (Distance < ClosestDistance)
			{
				Closest = &Candidate;
				ClosestDistance = Distance;
			}
		}
		Foe = Near.Num() > 0 ? *Near[FMath::RandHelper(Near.Num())] : *Closest;
	}

	FJRPGBattleWave& Wave = W->Waves.AddDefaulted_GetRef();
	Wave.Name = Foe.Key.ToString();
	Wave.Encounter = UJRPGEncounterLibrary::MakeSingleEnemyEncounter(Foe.Key);

	// O inimigo é sempre o do jogo: quem muda é o lutador, do level justo com folga até bem abaixo dele
	const int32 Slack = FMath::Max(InfinityRules.Slack - InfinityRules.SlackDrop * NewRound, InfinityRules.MinSlack);
	const int32 Level = FMath::Clamp((Foe.Level * Slack + 50) / 100, 1, Foe.MaxLevel);
	RunCourse.RoundLevels.FindOrAdd(Fighter).Rounds.Add(Level);
	RunCourse.Par.FindOrAdd(Fighter).Turns.Add(Foe.Par);
	MD_LOG(Log, TEXT("MuscleDome: Infinity, round %d: %s (level justo %d, folga %d%%, level %d, par %d)."),
		NewRound, *Foe.Key.ToString(), Foe.Level, Slack, Level, Foe.Par);
}

void AJRPGMuscleDome::HandleFieldShown()
{
	// Só as lutas do dome: fora de uma corrida a vista é de quem a pôs
	if (bRunActive)
	{
		ReturnToMenuCamera();
		SetUIOnWall(true);
		bFieldBack = true;
		// A contagem da luta que acabou abre já, com a câmera na parede (não espera o AfterFightDelay)
		if (GetWorldTimerManager().IsTimerActive(FightTimer))
		{
			GetWorldTimerManager().ClearTimer(FightTimer);
			ShowScreen(PendingTallyJS);
		}
	}
}

void AJRPGMuscleDome::SetUIOnWall(bool bOnWall)
{
	if (!WallScreen)
	{
		bOnWall = false;
	}
	if (bOnWall == bUIOnWall)
	{
		return;
	}
	bUIOnWall = bOnWall;
	const UGameInstance* GI = GetGameInstance();
	if (UWebUISubsystem* WebUI = GI ? GI->GetSubsystem<UWebUISubsystem>() : nullptr)
	{
		WebUI->SetUIOnWorldSurface(bOnWall);
		if (!bOnWall && WebUI->GetUITexture())
		{
			WebUI->ExecuteJS(TEXT("if (window.JRPGMuscleDome) { JRPGMuscleDome.wall(false); }"));
		}
	}
	if (WallScreen)
	{
		WallScreen->SetActorHiddenInGame(!bOnWall);
	}
	if (bOnWall)
	{
		RefreshWall();
		GetWorldTimerManager().SetTimer(WallTimer, this, &AJRPGMuscleDome::RefreshWall, 0.25f, true);
	}
	else
	{
		GetWorldTimerManager().ClearTimer(WallTimer);
	}
}

void AJRPGMuscleDome::RefreshWall()
{
	if (!WallScreen || !bUIOnWall)
	{
		return;
	}
	if (!WallMID)
	{
		UMaterialInterface* Base = WallMaterial.LoadSynchronous();
		UMeshComponent* Mesh = WallScreen->FindComponentByClass<UMeshComponent>();
		if (!Base || !Mesh)
		{
			if (!bWallWarned)
			{
				bWallWarned = true;
				MD_LOG(Warning, TEXT("MuscleDome: a UI na parede precisa de um WallScreen com malha e de um WallMaterial (%s)."),
					*WallMaterial.ToString());
			}
			return;
		}
		WallMID = UMaterialInstanceDynamic::Create(Base, this);
		for (int32 i = 0; i < FMath::Max(1, Mesh->GetNumMaterials()); ++i)
		{
			Mesh->SetMaterial(i, WallMID);
		}
	}
	const UGameInstance* GI = GetGameInstance();
	UWebUISubsystem* WebUI = GI ? GI->GetSubsystem<UWebUISubsystem>() : nullptr;
	UTexture2D* Tex = WebUI ? WebUI->GetUITexture() : nullptr;
	if (!Tex)
	{
		return;   // o shell ainda não desenhou o primeiro quadro
	}
	// O shell pode ter sido criado depois de a parede ligar: reaplicar é de graça (o widget ignora se já está assim)
	WebUI->SetUIOnWorldSurface(true);
	WallMID->SetTextureParameterValue(TEXT("UITexture"), Tex);
	WallMID->SetScalarParameterValue(TEXT("SourceAspect"), (float)Tex->GetSizeX() / FMath::Max(1, Tex->GetSizeY()));
	WallMID->SetScalarParameterValue(TEXT("TargetAspect"), WallAspect);
	// A cada vez: o documento do shell pode ainda não ter o JRPGMuscleDome (ou ter sido recarregado); no JS, repetir é
	// de graça
	WebUI->ExecuteJS(FString::Printf(TEXT("if (window.JRPGMuscleDome) { JRPGMuscleDome.wall(true, %s); }"),
		*FString::SanitizeFloat(WallAspect)));
}

void AJRPGMuscleDome::ReturnToMenuCamera()
{
	AActor* Target = MenuCamera ? MenuCamera.Get() : ViewBeforeFight.Get();
	APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0);
	if (!PC || !Target)
	{
		return;
	}
	// Corte seco: a tela ainda está preta, e um blend pendente da arena (rumo ao personagem) é substituído por este
	PC->SetViewTargetWithBlend(Target, 0.0f);
}

void AJRPGMuscleDome::HandleBattleEnded(EJRPGBattleResult Result)
{
	if (Phase != EPhase::Fighting)
	{
		return; // uma luta que não é nossa
	}

	UGameInstance* GI = GetGameInstance();
	UPartySubsystem* Party = GI ? GI->GetSubsystem<UPartySubsystem>() : nullptr;
	const UBattleSubsystem* Battle = GI ? GI->GetSubsystem<UBattleSubsystem>() : nullptr;
	if (Battle)
	{
		// A luta inteira num bloco só do diário (uma escrita no disco)
		FString Fight = FString::Printf(TEXT("fim da luta do round %d: %s"), Round, *UEnum::GetValueAsString(Result));
		for (const FJRPGBattleEvent& Event : Battle->GetEventLog())
		{
			Fight += FString::Printf(TEXT("\n  %d %s"), Event.Frame, *Battle->DescribeEvent(Event));
		}
		FJRPGMuscleDomeDiary::Get().Add(Fight);
	}
	FJRPGPartyMember Member;
	const bool bWon = Result == EJRPGBattleResult::Victory && Party && Party->GetMember(Fighter, Member) && !Member.IsDead();

	if (bWon)
	{
		WinRound(Battle ? Battle->GetState().Round : 1, FMath::Max(GetWorld()->GetRealTimeSeconds() - FightStartTime, 0.0));
	}
	else
	{
		// Derrota, fuga ou luta abortada: game over (só o Infinity vai para o ranking)
		PendingTallyJS = EndInDefeatJS();
		Phase = EPhase::Result;
		bCleared = false;
	}
	// Abre quando a câmera volta para a parede (HandleFieldShown); o timer é a reserva se esse aviso não chegar.
	// Se a cena já saiu antes do fim da luta, abre no próximo tick
	GetWorldTimerManager().SetTimer(FightTimer, FTimerDelegate::CreateWeakLambda(this, [this]() { ShowScreen(PendingTallyJS); }),
		bFieldBack ? 0.01f : FMath::Max(AfterFightDelay, 0.01f), false);
}

void AJRPGMuscleDome::WinRound(int32 Turns, double FightSeconds)
{
	UGameInstance* GI = GetGameInstance();
	UPartySubsystem* Party = GI ? GI->GetSubsystem<UPartySubsystem>() : nullptr;
	FJRPGPartyMember Member;
	if (!Party || !Party->GetMember(Fighter, Member))
	{
		return;
	}
	// Os pontos são os nossos (ScoreRound), com o HP da luta que acabou
	const int32 RoundPoints = ScoreRound(Turns, Member.HP, Member.MaxHP, FMath::Max(HPBeforeFight - Member.HP, 0));
	RunFightSeconds += FightSeconds;
	FRoundFact& Fact = RunFacts.AddDefaulted_GetRef();
	Fact.Turns = Turns;
	Fact.HP = Member.HP;
	Fact.MaxHP = Member.MaxHP;
	Fact.Combo = BestComboThisFight();
	Fact.TimeMs = static_cast<int32>(FMath::Clamp(FightSeconds * 1000.0, 1.0, 86400000.0));
	StyleBonusThisFight(&Fact.Style);
	RunMaxHit = FMath::Max(RunMaxHit, Fact.Combo);
	Total += RoundPoints;
	LastFightHP = Member.HP;
	LastFightMaxHP = Member.MaxHP;
	// O level do próximo round entra antes da recuperação: a % de HP fica, e a cura é sobre o máximo novo
	if (Round < Rounds)
	{
		if (IsInfinityRun())
		{
			AddInfinityRound();
		}
		if (!SetFighterForRound(RunCourse, Fighter, Round + 1))
		{
			MD_LOG(Error, TEXT("MuscleDome: %s ficou no level do round %d."), *Fighter.ToString(), Round);
		}
		Party->GetMember(Fighter, Member);
	}
	const int32 MaxHP = Member.MaxHP;
	FString Rows;
	if (IsInfinityRun())
	{
		// Uma linha só, fixa: a do original cresce com o round e, sem fim, encheria tudo
		const bool bBoss = Round % InfinityRules.BossEvery == 0;
		const int32 Recovery = static_cast<int32>(static_cast<int64>(MaxHP) * (bBoss ? InfinityRules.BossHeal : InfinityRules.Heal) / 100);
		Party->HealHP(Fighter, Recovery);
		Rows = FString::Printf(TEXT("recovery:%d"), Recovery);
	}
	else
	{
		// A contagem do original (FUN_801D1184): três linhas de HP em % do máximo
		const int32 RowRound = Round * 2 * MaxHP / 100;
		const int32 RowTurns = FMath::Min(Turns, 8) * MaxHP / 100;
		const int32 RowOutcome = OutcomePercent * MaxHP / 100;
		Party->HealHP(Fighter, RowRound + RowTurns + RowOutcome);
		Rows = FString::Printf(TEXT("round:%d,turns:%d,outcome:%d"), RowRound, RowTurns, RowOutcome);
	}

	PendingTallyJS = FString::Printf(TEXT("tally({round:%d,hp:%d,hpMax:%d,rows:{%s},points:%d,total:%d})"),
		Round, Member.HP, MaxHP, *Rows, RoundPoints, Total);
	Phase = EPhase::Tally;
}

void AJRPGMuscleDome::PreloadRound() const
{
	const AJRPGBattleWaves* W = GetWaves();
	UJRPGBattleSceneSubsystem* Scene = GetWorld() ? GetWorld()->GetSubsystem<UJRPGBattleSceneSubsystem>() : nullptr;
	if (!Scene || !W || !W->Waves.IsValidIndex(Round - 1) || bSimulating)
	{
		return;
	}
	TArray<FName> Enemies;
	for (const FJRPGEncounterEnemy& Enemy : W->Waves[Round - 1].Encounter.Enemies)
	{
		Enemies.AddUnique(Enemy.EnemyKey);
	}
	Scene->PreloadFight({ Fighter }, Enemies);
}

// ---------------------------------------------------------------------------------------------
// Teste: a vitória simulada
// ---------------------------------------------------------------------------------------------

void AJRPGMuscleDome::SimulateWin(FName CourseKey, FName FighterKey)
{
#if !UE_BUILD_SHIPPING
	const int32 Index = Courses.IndexOfByPredicate([CourseKey](const FJRPGMuscleDomeCourse& Course) { return Course.Key == CourseKey; });
	const int32 FighterIndex = Fighters.IndexOfByKey(FighterKey);
	if (Phase != EPhase::Menu || Index == INDEX_NONE || FighterIndex == INDEX_NONE || Courses[Index].Kind == EJRPGMuscleDomeCourseKind::Infinity)
	{
		UE_LOG(LogTemp, Warning, TEXT("MuscleDome: SimulateWin %s %s — precisa do menu aberto no play, de um curso (menos o Infinity) e de um lutador."),
			*CourseKey.ToString(), *FighterKey.ToString());
		return;
	}
	bSimulating = true;
	OpenRun(Index, FighterIndex, true);
#endif
}

void AJRPGMuscleDome::SimulateWinInPlay()
{
#if !UE_BUILD_SHIPPING
	// O botão do Details é do ator do mapa aberto no editor; quem joga é a cópia dele no play
	for (const FWorldContext& Context : GEngine->GetWorldContexts())
	{
		const UWorld* World = Context.World();
		if (World && World->IsGameWorld())
		{
			if (AJRPGMuscleDome* Dome = Cast<AJRPGMuscleDome>(UGameplayStatics::GetActorOfClass(World, StaticClass())); Dome && Dome->Fighters.Num() > 0)
			{
				Dome->SimulateWin(TEXT("beginner"), Dome->Fighters[0]);
				return;
			}
		}
	}
	UE_LOG(LogTemp, Warning, TEXT("MuscleDome: dê play e espere o menu antes de simular."));
#endif
}

void AJRPGMuscleDome::FinishSimulatedRun()
{
	UGameInstance* GI = GetGameInstance();
	UPartySubsystem* Party = GI ? GI->GetSubsystem<UPartySubsystem>() : nullptr;
	const FJRPGMuscleDomePar* Par = RunCourse.Par.Find(Fighter);
	for (;; ++Round)
	{
		if (FJRPGPartyMember* Member = Party ? Party->FindMemberForWrite(Fighter) : nullptr)
		{
			HPBeforeFight = Member->HP;
			Member->HP = FMath::Max(Member->HP - Member->MaxHP * FMath::RandRange(5, 30) / 100, 1);
		}
		const int32 ParTurns = Par && Par->Turns.IsValidIndex(Round - 1) ? FMath::Max(Par->Turns[Round - 1], 1) : 2;
		// As lutas somadas ficam abaixo dos 5 s de folga que o servidor dá para o relógio
		WinRound(ParTurns + FMath::RandRange(0, 2), 4.5 / Rounds * FMath::FRandRange(0.7, 1.0));
		if (Round >= Rounds)
		{
			break;
		}
	}
	NextRoundOrClear();
}

void AJRPGMuscleDome::NextRoundOrClear()
{
	if (Round < Rounds)
	{
		++Round;
		Phase = EPhase::RoundCard;
		PreloadRound();
		ShowScreen(FString::Printf(TEXT("roundCard(%d)"), Round));
		return;
	}
	// O bônus do fim: o HP que sobrou depois da última luta (antes da recuperação do round)
	if (LastFightMaxHP > 0)
	{
		const int64 Bonus = static_cast<int64>(ClearBonus) * RunCourse.ScoreMultiplier
			* FMath::Clamp(LastFightHP, 0, LastFightMaxHP) / LastFightMaxHP;
		Total = static_cast<int32>(FMath::Min<int64>(static_cast<int64>(Total) + Bonus, MAX_int32));
	}
	Phase = EPhase::Result;
	bCleared = true;
	RecordRank();
	ShowScreen(FString::Printf(TEXT("courseClear({total:%d,time:%d,hits:%d%s})"), Total,
		static_cast<int32>(FMath::Min(RunFightSeconds * 1000.0, static_cast<double>(MAX_int32))), RunMaxHit, *OnlineEndJS()));
}

void AJRPGMuscleDome::EndRun()
{
	UGameInstance* GI = GetGameInstance();
	if (UPartySubsystem* Party = GI ? GI->GetSubsystem<UPartySubsystem>() : nullptr)
	{
		Party->LoadPartyState(SavedRoster);
	}
	if (UCoreSubsystem* Core = GI ? GI->GetSubsystem<UCoreSubsystem>() : nullptr)
	{
		Core->SetMaxLevel(SavedMaxLevel);
		for (const TPair<FName, int32>& Cap : SavedStatCaps)
		{
			Core->SetStatCap(Cap.Key, Cap.Value);
		}
	}
	SavedRoster.Reset();
	SavedStatCaps.Reset();
	RunTicket.Reset();
	RunNote.Reset();
	RunEnemies.Reset();
	bRunActive = false;
	bSimulating = false;
	CourseIndex = -1;
	Fighter = NAME_None;
	Round = 0;
}

// ---------------------------------------------------------------------------------------------
// Telas
// ---------------------------------------------------------------------------------------------

void AJRPGMuscleDome::ShowScreen(const FString& JSCall)
{
	PendingScreenJS = JSCall;
	ScreenRetries = 0;
	GetWorldTimerManager().ClearTimer(ScreenTimer);
	RetryScreen();
}

void AJRPGMuscleDome::RetryScreen()
{
	const UGameInstance* GI = GetGameInstance();
	UWebUISubsystem* WebUI = GI ? GI->GetSubsystem<UWebUISubsystem>() : nullptr;
	if (WebUI)
	{
		const EJRPGUIState State = WebUI->GetUIState();
		if ((State == EJRPGUIState::HudOnly || State == EJRPGUIState::MuscleDomeOpen) && WebUI->CallMuscleDome(PendingScreenJS))
		{
			PendingScreenJS.Reset();
			return;
		}
	}
	if (++ScreenRetries > MaxScreenRetries)
	{
		MD_LOG(Error, TEXT("MuscleDome: a UI não abriu para '%s' (estado da UI preso?)."), *PendingScreenJS);
		return;
	}
	GetWorldTimerManager().SetTimer(ScreenTimer, this, &AJRPGMuscleDome::RetryScreen, 0.25f, false);
}

FString AJRPGMuscleDome::BuildCoursesJS() const
{
	// Um lutador → valor, no formato {vahn:80,noa:95,gala:65}
	auto PerFighter = [this](const TMap<FName, int32>& Map)
	{
		TArray<FString> Parts;
		for (const FName& Key : Fighters)
		{
			Parts.Add(FString::Printf(TEXT("%s:%d"), *JRPGWebUI::ToJSStringLiteral(Lower(Key)), Map.FindRef(Key)));
		}
		return FString::Printf(TEXT("{%s}"), *FString::Join(Parts, TEXT(",")));
	};

	TArray<FString> CourseParts;
	for (const FJRPGMuscleDomeCourse& Course : Courses)
	{
		FString Entry = FString::Printf(TEXT("{key:%s,rounds:%d,stars:%d,kind:%s"),
			*JRPGWebUI::ToJSStringLiteral(Lower(Course.Key)), CountRounds(Course), Course.Stars,
			*JRPGWebUI::ToJSStringLiteral(CourseKindToJS(Course.Kind)));
		bool bHasBonus = false;
		for (const TPair<FName, int32>& Pair : Course.Bonus)
		{
			bHasBonus |= Pair.Value > 0;
		}
		if (bHasBonus)
		{
			Entry += TEXT(",bonus:") + PerFighter(Course.Bonus);
		}
		CourseParts.Add(Entry + TEXT("}"));
	}
	return FString::Printf(TEXT("[%s]"), *FString::Join(CourseParts, TEXT(",")));
}

FString AJRPGMuscleDome::BuildOpenPayloadJS(bool bWithIntro) const
{
	TArray<FString> FighterParts;
	for (const FName& Key : Fighters)
	{
		FighterParts.Add(FString::Printf(TEXT("{key:%s}"), *JRPGWebUI::ToJSStringLiteral(Lower(Key))));
	}

	FString Payload = FString::Printf(TEXT("{courses:%s,fighters:[%s],ranks:%s,settings:%s,version:%s,intro:%s"), *BuildCoursesJS(),
		*FString::Join(FighterParts, TEXT(",")), *BuildRanksJS(), *BuildSettingsJS(), *JRPGWebUI::ToJSStringLiteral(OnlineVersion), bWithIntro ? TEXT("true") : TEXT("false"));
	Payload += TEXT(",lang:") + JRPGWebUI::ToJSStringLiteral(GetLanguage());
	if (Online && Save)
	{
		Payload += FString::Printf(TEXT(",online:{mode:%d}"), Save->OnlineMode);
	}
	return Payload + TEXT("}");
}

FString AJRPGMuscleDome::BuildRanksJS() const
{
	TArray<FString> Parts;
	for (const FJRPGMuscleDomeRank& Rank : GetRanks())
	{
		Parts.Add(FString::Printf(TEXT("{course:%s,fighter:%s,points:%d,time:%d,hits:%d,rounds:%d}"), *JRPGWebUI::ToJSStringLiteral(Lower(Rank.Course)),
			*JRPGWebUI::ToJSStringLiteral(Lower(Rank.Fighter)), Rank.Points, Rank.TimeMs, Rank.MaxHit, Rank.Rounds));
	}
	return FString::Printf(TEXT("[%s]"), *FString::Join(Parts, TEXT(",")));
}

int32 AJRPGMuscleDome::CountRounds(const FJRPGMuscleDomeCourse& Course) const
{
	if (Course.Kind == EJRPGMuscleDomeCourseKind::Infinity)
	{
		return 0;   // sem fim
	}
	// Só conta as ondas do arquivo (a corrida carrega de verdade no 'start')
	FString Json;
	TSharedPtr<FJsonObject> Root;
	const TArray<TSharedPtr<FJsonValue>>* WaveValues = nullptr;
	if (LoadCourseJson(Course, Json)
		&& FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) && Root.IsValid()
		&& Root->TryGetArrayField(TEXT("waves"), WaveValues))
	{
		return WaveValues->Num();
	}
	MD_LOG(Warning, TEXT("MuscleDome: não li as ondas de '%s' (%s)."), *Course.Key.ToString(), *Course.WavesFile);
	// Sem o arquivo: o par mais longo diz quantos rounds o curso tem
	int32 Longest = 1;
	for (const TPair<FName, FJRPGMuscleDomePar>& FighterPar : Course.Par)
	{
		Longest = FMath::Max(Longest, FighterPar.Value.Turns.Num());
	}
	return Longest;
}

// ---------------------------------------------------------------------------------------------
// Save e ranking
// ---------------------------------------------------------------------------------------------

// Uma cadeia tem no máximo 16 comandos e uma Art soma alguns golpes: acima disto não sai de uma luta de verdade
static constexpr int32 MaxPlausibleHit = 64;
// O Infinity aperta para sempre: no simulador o melhor de 100 corridas cai no round 30
static constexpr int32 MaxPlausibleRounds = 500;

void AJRPGMuscleDome::LoadSave()
{
	Save = UJRPGMuscleDomeSave::LoadOrCreate();
	if (!Save)
	{
		return;
	}
	// Fica só o que passa em tudo: assinatura, curso e lutador conhecidos, pontos possíveis, sem cópias da mesma corrida
	TSet<FGuid> Seen;
	const int32 Dropped = Save->Ranks.RemoveAll([this, &Seen](const FJRPGMuscleDomeRank& Rank)
	{
		const FJRPGMuscleDomeCourse* Course = FindCourse(Rank.Course);
		const bool bInfinity = Course && Course->Kind == EJRPGMuscleDomeCourseKind::Infinity;
		const bool bValid = Course && IsKnownFighter(Rank.Fighter) && (bInfinity ? Rank.Rounds > 0 && Rank.Rounds <= MaxPlausibleRounds : Rank.Rounds == 0)
			&& Rank.Points > 0 && Rank.Points <= GetCourseMaxPoints(Rank.Course, bInfinity ? Rank.Rounds : MaxCourseRounds) && Rank.Id.IsValid() && !Seen.Contains(Rank.Id)
			&& Rank.TimeMs >= 0 && Rank.MaxHit >= 0 && Rank.MaxHit <= MaxPlausibleHit
			&& UJRPGMuscleDomeSave::IsSigned(Rank, RankingSecret);
		if (bValid)
		{
			Seen.Add(Rank.Id);
		}
		return !bValid;
	});
	if (Dropped > 0)
	{
		MD_LOG(Warning, TEXT("MuscleDome: %d entrada(s) do ranking descartada(s) — assinatura inválida, pontos impossíveis ou cópia."), Dropped);
		Save->Write();
	}
}

void AJRPGMuscleDome::RecordRank()
{
	if (!Save || Total <= 0 || !Courses.IsValidIndex(CourseIndex) || bSimulating)
	{
		return;
	}
	const FName CourseKey = Courses[CourseIndex].Key;
	FJRPGMuscleDomeRank Rank;
	Rank.Course = CourseKey;
	Rank.Fighter = Fighter;
	Rank.Points = Total;
	Rank.TimeMs = static_cast<int32>(FMath::Min(RunFightSeconds * 1000.0, static_cast<double>(MAX_int32)));
	Rank.MaxHit = RunMaxHit;
	Rank.Rounds = IsInfinityRun() ? Round - 1 : 0;
	Rank.Date = FDateTime::UtcNow();
	Rank.Id = FGuid::NewGuid();
	Rank.Signature = UJRPGMuscleDomeSave::Sign(Rank, RankingSecret);
	Save->Ranks.Add(Rank);

	// Só as MaxRanksPerCourse melhores deste curso ficam
	TArray<int32> OfCourse;
	for (int32 i = 0; i < Save->Ranks.Num(); ++i)
	{
		if (Save->Ranks[i].Course == CourseKey)
		{
			OfCourse.Add(i);
		}
	}
	if (OfCourse.Num() > MaxRanksPerCourse)
	{
		// A ordem do quadro: mais pontos; empate, menos tempo; empate, a mais antiga
		OfCourse.Sort([this](int32 A, int32 B)
		{
			const FJRPGMuscleDomeRank& RA = Save->Ranks[A];
			const FJRPGMuscleDomeRank& RB = Save->Ranks[B];
			if (RA.Points != RB.Points) return RA.Points > RB.Points;
			if (RA.TimeMs != RB.TimeMs) return (RA.TimeMs > 0 ? RA.TimeMs : MAX_int32) < (RB.TimeMs > 0 ? RB.TimeMs : MAX_int32);
			return RA.Date < RB.Date;
		});
		TArray<int32> Drop(OfCourse.GetData() + MaxRanksPerCourse, OfCourse.Num() - MaxRanksPerCourse);
		Drop.Sort([](int32 A, int32 B) { return A > B; });
		for (const int32 Index : Drop)
		{
			Save->Ranks.RemoveAt(Index);
		}
	}
	Save->Write();
	MD_LOG(Log, TEXT("MuscleDome: %s com %s, %d pontos — no ranking."), *CourseKey.ToString(), *Fighter.ToString(), Total);
}

// ---------------------------------------------------------------------------------------------
// Online: o ranking, o balanceamento e a estatística
// ---------------------------------------------------------------------------------------------

void AJRPGMuscleDome::StartOnline()
{
	if (!Save || (GIsEditor && !bOnlineInEditor))
	{
		return;
	}
	if (Save->PlayerSeed.IsEmpty())
	{
		Save->PlayerSeed = FGuid::NewGuid().ToString(EGuidFormats::Digits);
		Save->Write();
	}
	FJRPGMuscleDomeOnlineConfig Config;
	Config.Url = OnlineUrl;
	Config.Version = OnlineVersion;
	Config.Key = OnlineKey;
	Config.PackPublicKey = PackPublicKey;
	Config.PlayerId = FJRPGMuscleDomeOnline::MakePlayerId(RankingSecret, Save->PlayerSeed);
	Online = FJRPGMuscleDomeOnline::Create(Config);
	if (!Online)
	{
		return;
	}
	if (Save->OnlineMode >= 0 && Save->TermsAnswered != TermsVersion)
	{
		Save->OnlineMode = -1;   // os termos mudaram: a UI pergunta de novo
	}
	// O último balanceamento baixado vale mesmo sem conexão
	if (!Save->PackData.IsEmpty())
	{
		ApplyPack(Save->PackData, Save->PackSign);
	}
	if (IsOnline())
	{
		SayHello();
	}
}

void AJRPGMuscleDome::CallOpenMenu(const FString& JSCall)
{
	const UGameInstance* GI = GetGameInstance();
	UWebUISubsystem* WebUI = GI ? GI->GetSubsystem<UWebUISubsystem>() : nullptr;
	if (WebUI && WebUI->GetUIState() == EJRPGUIState::MuscleDomeOpen)
	{
		WebUI->CallMuscleDome(JSCall);
	}
}

void AJRPGMuscleDome::SayHello(TFunction<void()> Then)
{
	const int32 Mode = Save ? Save->OnlineMode : 0;
	const FString PC = Mode == 2 ? DescribePC() : TEXT("null");
	Online->Post(TEXT("/v1/hello"), FString::Printf(TEXT("{\"pack\":%d,\"pc\":%s}"), PackNumber, *PC),
		[Weak = MakeWeakObjectPtr(this), Then = MoveTemp(Then)](int32 Status, const TSharedPtr<FJsonObject>& Body)
	{
		AJRPGMuscleDome* Self = Weak.Get();
		if (!Self || !Self->Save)
		{
			return;
		}
		const TSharedPtr<FJsonObject>* Pack = nullptr;
		FString Data, Sign;
		// No meio de uma corrida nada troca: o próximo 'start' pede de novo (409 new_pack)
		if (Status == 200 && !Self->bRunActive && Body->TryGetObjectField(TEXT("pack"), Pack) && (*Pack)->TryGetStringField(TEXT("data"), Data)
			&& (*Pack)->TryGetStringField(TEXT("sign"), Sign) && Self->ApplyPack(Data, Sign))
		{
			Self->Save->PackData = Data;
			Self->Save->PackSign = Sign;
			Self->Save->Write();
			Self->CallOpenMenu(FString::Printf(TEXT("setCourses(%s)"), *Self->BuildCoursesJS()));
		}
		if (Status == 200 && Self->IsOnline())
		{
			Self->SendNextPending();
		}
		if (Then)
		{
			Then();
		}
	});
}

bool AJRPGMuscleDome::ApplyPack(const FString& Data, const FString& Sign)
{
	int32 Number = 0;
	const TSharedPtr<FJsonObject> Pack = Online->OpenPack(Data, Sign, Number);
	if (!Pack)
	{
		return false;
	}
	auto Reject = [Number](const FString& Why)
	{
		MD_LOG(Error, TEXT("MuscleDome: balanceamento %d recusado — %s."), Number, *Why);
		return false;
	};
	auto IsEnemy = [](const TSharedPtr<FJsonValue>& Value)
	{
		const TSharedPtr<FJsonObject>* Row = nullptr;
		FString Key;
		FJRPGEnemyData Enemy;
		return Value.IsValid() && Value->TryGetObject(Row) && (*Row)->TryGetStringField(TEXT("key"), Key) && UJRPGEncounterLibrary::GetEnemyData(FName(*Key), Enemy);
	};

	// Numa cópia: ou o pacote inteiro serve, ou nada muda
	TArray<FJRPGMuscleDomeCourse> NewCourses = Courses;
	TMap<FName, FString> NewWaves;
	for (FJRPGMuscleDomeCourse& Course : NewCourses)
	{
		const FString Key = Lower(Course.Key);
		const TSharedPtr<FJsonObject>* Entry = nullptr;
		const TSharedPtr<FJsonObject>* WavesObject = nullptr;
		if (!Pack->TryGetObjectField(Key, Entry) || !(*Entry)->TryGetObjectField(TEXT("waves"), WavesObject))
		{
			return Reject(TEXT("falta o curso ") + Key);
		}
		FString& Json = NewWaves.Add(Course.Key);
		if (!FJsonSerializer::Serialize(WavesObject->ToSharedRef(), TJsonWriterFactory<>::Create(&Json)))
		{
			return Reject(Key);
		}

		if (Course.Kind == EJRPGMuscleDomeCourseKind::Infinity)
		{
			for (const TCHAR* Field : { TEXT("enemies"), TEXT("bosses") })
			{
				const TArray<TSharedPtr<FJsonValue>>* Rows = nullptr;
				if (!(*WavesObject)->TryGetArrayField(Field, Rows) || Rows->Num() == 0)
				{
					return Reject(Key + TEXT(" sem ") + Field);
				}
				for (const TSharedPtr<FJsonValue>& Row : *Rows)
				{
					if (!IsEnemy(Row))
					{
						return Reject(Key + TEXT(" com um inimigo que este jogo não tem"));
					}
				}
			}
			continue;
		}

		const TArray<TSharedPtr<FJsonValue>>* CourseWaves = nullptr;
		if (!(*WavesObject)->TryGetArrayField(TEXT("waves"), CourseWaves) || CourseWaves->Num() < 1 || CourseWaves->Num() > MaxCourseRounds)
		{
			return Reject(Key + TEXT(" sem ondas ou com ondas demais"));
		}
		for (const TSharedPtr<FJsonValue>& Wave : *CourseWaves)
		{
			const TSharedPtr<FJsonObject>* WaveObject = nullptr;
			const TArray<TSharedPtr<FJsonValue>>* Enemies = nullptr;
			if (!Wave.IsValid() || !Wave->TryGetObject(WaveObject) || !(*WaveObject)->TryGetArrayField(TEXT("enemies"), Enemies) || Enemies->Num() != 1 || !IsEnemy((*Enemies)[0]))
			{
				return Reject(Key + TEXT(" com um inimigo que este jogo não tem"));
			}
		}
		for (const FName& Hero : Fighters)
		{
			auto Read = [Entry, &Hero, Count = CourseWaves->Num()](const TCHAR* Field, TArray<int32>& Out)
			{
				const TSharedPtr<FJsonObject>* PerFighter = nullptr;
				const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
				if (!(*Entry)->TryGetObjectField(Field, PerFighter) || !(*PerFighter)->TryGetArrayField(Lower(Hero), Values) || Values->Num() != Count)
				{
					return false;
				}
				Out.Reset();
				for (const TSharedPtr<FJsonValue>& Value : *Values)
				{
					int32 Parsed = 0;
					if (!Value.IsValid() || !Value->TryGetNumber(Parsed) || Parsed < 1 || Parsed > UCoreSubsystem::AbsoluteMaxLevel)
					{
						return false;
					}
					Out.Add(Parsed);
				}
				return true;
			};
			const TSharedPtr<FJsonObject>* BonusObject = nullptr;
			int32 Bonus = 0;
			if (!Read(TEXT("levels"), Course.RoundLevels.FindOrAdd(Hero).Rounds) || !Read(TEXT("par"), Course.Par.FindOrAdd(Hero).Turns)
				|| !(*Entry)->TryGetObjectField(TEXT("bonus"), BonusObject) || !(*BonusObject)->TryGetNumberField(Lower(Hero), Bonus) || Bonus < 0 || Bonus > MaxCourseBonus)
			{
				return Reject(FString::Printf(TEXT("%s sem os levels de %s"), *Key, *Hero.ToString()));
			}
			Course.Bonus.Add(Hero, Bonus);
		}
	}
	Courses = MoveTemp(NewCourses);
	PackWaves = MoveTemp(NewWaves);
	PackNumber = Number;
	MD_LOG(Log, TEXT("MuscleDome: balanceamento %d do servidor em uso."), Number);
	return true;
}

bool AJRPGMuscleDome::LoadCourseJson(const FJRPGMuscleDomeCourse& Course, FString& OutJson) const
{
	if (const FString* FromPack = PackWaves.Find(Course.Key))
	{
		OutJson = *FromPack;
		return true;
	}
	return FFileHelper::LoadFileToString(OutJson, *AJRPGBattleWaves::ResolveWavesFilePath(Course.WavesFile));
}

void AJRPGMuscleDome::SetOnlineMode(int32 Mode)
{
	if (!Online || !Save || Save->OnlineMode == Mode)
	{
		return;
	}
	Save->OnlineMode = Mode;
	Save->TermsAnswered = TermsVersion;
	Save->Write();
	GetWorldTimerManager().ClearTimer(HelloTimer);
	// Desligou: só para de mandar, o que já está no servidor fica
	if (Mode > 0)
	{
		GetWorldTimerManager().SetTimer(HelloTimer, FTimerDelegate::CreateWeakLambda(this, [this]() { if (IsOnline()) { SayHello(); } }), 0.8f, false);
	}
}

void AJRPGMuscleDome::OpenRun(int32 InCourseIndex, int32 FighterIndex, bool bMayUpdate)
{
	RunTicket.Reset();
	RunNote.Reset();
	RunEnemies.Reset();
	if (!IsOnline())
	{
		BeginRun(InCourseIndex, FighterIndex);
		return;
	}
	Phase = EPhase::Starting;
	Online->Post(TEXT("/v1/run"), FString::Printf(TEXT("{\"course\":\"%s\",\"fighter\":\"%s\",\"pack\":%d}"),
		*Lower(Courses[InCourseIndex].Key), *Lower(Fighters[FighterIndex]), PackNumber),
		[Weak = MakeWeakObjectPtr(this), InCourseIndex, FighterIndex, bMayUpdate](int32 Status, const TSharedPtr<FJsonObject>& Body)
	{
		AJRPGMuscleDome* Self = Weak.Get();
		if (!Self || Self->Phase != EPhase::Starting)
		{
			return;
		}
		if (Status == 409 && bMayUpdate)
		{
			// O balanceamento mudou com o jogo aberto: baixa e tenta mais uma vez
			Self->SayHello([Weak, InCourseIndex, FighterIndex]()
			{
				if (AJRPGMuscleDome* Again = Weak.Get(); Again && Again->Phase == EPhase::Starting)
				{
					Again->OpenRun(InCourseIndex, FighterIndex, false);
				}
			});
			return;
		}
		if (Status == 200 && Body->TryGetStringField(TEXT("ticket"), Self->RunTicket))
		{
			const TArray<TSharedPtr<FJsonValue>>* Enemies = nullptr;
			if (Body->TryGetArrayField(TEXT("enemies"), Enemies))
			{
				for (const TSharedPtr<FJsonValue>& Enemy : *Enemies)
				{
					Self->RunEnemies.Add(FName(*Enemy->AsString()));
				}
			}
		}
		else
		{
			Self->RunNote = Status == 426 ? TEXT("update") : TEXT("offline");
			MD_LOG(Log, TEXT("MuscleDome: corrida só no ranking local (HTTP %d)."), Status);
		}
		Self->BeginRun(InCourseIndex, FighterIndex);
	});
}

void AJRPGMuscleDome::BeginRun(int32 InCourseIndex, int32 FighterIndex)
{
	Phase = EPhase::Starting;
	if (!StartRun(InCourseIndex, FighterIndex))
	{
		MD_LOG(Warning, TEXT("MuscleDome: a corrida não começou (curso %d, lutador %d)."), InCourseIndex, FighterIndex);
		Phase = EPhase::Menu;
		bSimulating = false;
		ShowScreen(TEXT("menu()"));
	}
	else if (bSimulating)
	{
		FinishSimulatedRun();
	}
}

FString AJRPGMuscleDome::OnlineEndJS() const
{
	if (!RunTicket.IsEmpty() && RunFacts.Num() > 0)
	{
		return FString::Printf(TEXT(",register:{name:%s}"), *JRPGWebUI::ToJSStringLiteral(Save ? Save->PlayerName : FString()));
	}
	return RunNote.IsEmpty() ? FString() : FString::Printf(TEXT(",note:'%s'"), *RunNote);
}

void AJRPGMuscleDome::RegisterRun(const FString& Name)
{
	if (Name.IsEmpty() || !Save || !Online)
	{
		RunTicket.Reset();   // ele não quis mandar
		return;
	}
	// O filtro de verdade é o do servidor; aqui só o que caberia num nome (o texto vai para dentro de um JSON)
	bool bValid = Name.Len() >= 3 && Name.Len() <= 12;
	for (const TCHAR C : Name)
	{
		bValid &= (C >= TEXT('0') && C <= TEXT('9')) || (C >= TEXT('A') && C <= TEXT('Z')) || (C >= TEXT('a') && C <= TEXT('z'))
			|| (C >= 0xC0 && C <= 0xFF && C != 0xD7 && C != 0xF7) || C == TEXT(' ') || C == TEXT('-') || C == TEXT('_');
	}
	if (!bValid)
	{
		CallOpenMenu(TEXT("registered({status:'bad_name'})"));
		return;
	}
	TArray<FString> RoundParts;
	for (int32 i = 0; i < FMath::Min(RunFacts.Num(), MaxOnlineInfinityRounds); ++i)
	{
		const FRoundFact& Fact = RunFacts[i];
		RoundParts.Add(FString::Printf(TEXT("{\"turns\":%d,\"hp\":%d,\"hpMax\":%d,\"style\":\"%s\",\"combo\":%d,\"timeMs\":%d}"),
			Fact.Turns, Fact.HP, Fact.MaxHP, Fact.Style, Fact.Combo, Fact.TimeMs));
	}
	// Na fila antes de sair: fechar o jogo no meio do envio não perde a corrida
	Save->Pending.RemoveAll([this](const FJRPGMuscleDomePendingRun& Run) { return Run.Ticket == RunTicket; });
	if (Save->Pending.Num() >= MaxPending)
	{
		Save->Pending.RemoveAt(0);
	}
	FJRPGMuscleDomePendingRun& Run = Save->Pending.AddDefaulted_GetRef();
	Run.Ticket = RunTicket;
	Run.Name = Name;
	Run.Rounds = FString::Printf(TEXT("[%s]"), *FString::Join(RoundParts, TEXT(",")));
	Save->Write();
	SendPending(RunTicket, true);
}

void AJRPGMuscleDome::SendPending(const FString& Ticket, bool bShow)
{
	const FJRPGMuscleDomePendingRun* Run = Save->Pending.FindByPredicate([&Ticket](const FJRPGMuscleDomePendingRun& R) { return R.Ticket == Ticket; });
	if (!Run)
	{
		return;
	}
	const FString Name = Run->Name.IsEmpty() ? Save->PlayerName : Run->Name;
	Online->Post(TEXT("/v1/score"), FString::Printf(TEXT("{\"ticket\":\"%s\",\"name\":\"%s\",\"rounds\":%s}"), *Run->Ticket, *Name, *Run->Rounds),
		[Weak = MakeWeakObjectPtr(this), Ticket, Name, bShow](int32 Status, const TSharedPtr<FJsonObject>& Body)
	{
		AJRPGMuscleDome* Self = Weak.Get();
		if (!Self || !Self->Save)
		{
			return;
		}
		Self->bSendingPending = false;
		FString Error, JS;
		if (Body)
		{
			Body->TryGetStringField(TEXT("error"), Error);
		}
		// Pode já ter saído da fila (cheia, ou enviada duas vezes): Drop não faz nada então
		FJRPGMuscleDomePendingRun* Queued = Self->Save->Pending.FindByPredicate([&Ticket](const FJRPGMuscleDomePendingRun& R) { return R.Ticket == Ticket; });
		auto Drop = [Self, &Ticket]() { Self->Save->Pending.RemoveAll([&Ticket](const FJRPGMuscleDomePendingRun& R) { return R.Ticket == Ticket; }); };
		bool bNext = true;
		if (Status == 200)
		{
			int32 Place = 0, PlaceAll = 0, Points = 0;
			FString Result;
			Body->TryGetNumberField(TEXT("place"), Place);
			Body->TryGetNumberField(TEXT("placeAll"), PlaceAll);
			Body->TryGetNumberField(TEXT("points"), Points);
			Body->TryGetStringField(TEXT("status"), Result);
			Self->Save->PlayerName = Name;
			Drop();
			JS = FString::Printf(TEXT("{status:'%s',place:%d,placeAll:%d,points:%d}"), Result == TEXT("ok") ? TEXT("ok") : TEXT("review"), Place, PlaceAll, Points);
			MD_LOG(Log, TEXT("MuscleDome: corrida no ranking online (%s, %d pontos, lugar %d)."), *Result, Points, Place);
			if (bShow && Points != Self->Total)
			{
				MD_LOG(Warning, TEXT("MuscleDome: o servidor contou %d pontos e o jogo %d — as regras dos dois não são as mesmas."), Points, Self->Total);
			}
		}
		else if (Error == TEXT("bad_name") || Error == TEXT("name_taken"))
		{
			// Com o jogador na tela ele escolhe outro; na fila, espera o próximo nome aceito
			bNext = false;
			if (bShow)
			{
				Drop();
			}
			else if (Queued)
			{
				Queued->Name.Reset();
				if (Self->Save->PlayerName == Name)
				{
					Self->Save->PlayerName.Reset();   // senão ela iria de novo com o mesmo nome recusado
				}
			}
			JS = FString::Printf(TEXT("{status:'%s'}"), *Error);
		}
		else if (Status == 0 || Status == 429 || Status == 426 || Status >= 500)
		{
			// Continua na fila. Uma versão nova do jogo ainda pode mandar a corrida
			bNext = false;
			JS = Status == 426 ? TEXT("{status:'update'}") : TEXT("{status:'queued'}");
		}
		else
		{
			Drop();
			JS = TEXT("{status:'rejected'}");
			MD_LOG(Warning, TEXT("MuscleDome: o servidor recusou a corrida (HTTP %d, %s)."), Status, *Error);
		}
		Self->Save->Write();
		if (bShow)
		{
			Self->CallOpenMenu(FString::Printf(TEXT("registered(%s)"), *JS));
		}
		if (bNext)
		{
			Self->SendNextPending();
		}
	});
}

void AJRPGMuscleDome::SendNextPending()
{
	if (bSendingPending || !IsOnline())
	{
		return;
	}
	// A corrida que está na tela do nome tem o envio dela
	const FJRPGMuscleDomePendingRun* Run = Save->Pending.FindByPredicate([this](const FJRPGMuscleDomePendingRun& R)
	{
		return R.Ticket != RunTicket && !(R.Name.IsEmpty() && Save->PlayerName.IsEmpty());
	});
	if (Run)
	{
		bSendingPending = true;
		SendPending(FString(Run->Ticket), false);
	}
}

FString AJRPGMuscleDome::GetLanguage() const
{
	if (Save && !Save->Language.IsEmpty())
	{
		return Save->Language;
	}
	// "pt-BR" -> "pt", "fil-PH" -> "fil"
	FString Windows = FPlatformMisc::GetDefaultLanguage().ToLower();
	Windows.Split(TEXT("-"), &Windows, nullptr);
	return Windows.Len() >= 2 && Windows.Len() <= 3 && FChar::IsAlpha(Windows[0]) && FChar::IsAlpha(Windows[1]) ? Windows : TEXT("en");
}

FString AJRPGMuscleDome::DescribePC() const
{
	return FJRPGMuscleDomeOnline::DescribePC(GetLanguage(),
		GIsEditor ? Scalability::GetQualityLevels().GetSingleQualityLevel() : GEngine->GetGameUserSettings()->GetOverallScalabilityLevel());
}

void AJRPGMuscleDome::SendFeedback(const FString& Kind, const FString& Text)
{
	static const TCHAR* const Kinds[] = { TEXT("bug"), TEXT("idea"), TEXT("balance"), TEXT("other") };
	bool bKnown = false;
	for (const TCHAR* Each : Kinds)
	{
		bKnown |= Kind == Each;
	}
	// O servidor filtra de novo; daqui não sai controle nem metade de um caractere (o JSON ficaria inválido)
	FString Clean;
	for (const TCHAR C : Text.Left(500))
	{
		if (C >= 32 && !(C >= 127 && C < 160) && !(C >= 0xD800 && C < 0xE000) && C < 0xFFFE)
		{
			Clean.AppendChar(C);
		}
	}
	if (!Online || bSendingFeedback || !bKnown || Clean.TrimStartAndEnd().Len() < 5)
	{
		CallOpenMenu(TEXT("feedbackSent('offline')"));
		return;
	}
	const FString Log = Kind == TEXT("bug") ? FJRPGMuscleDomeDiary::Get().MakeReport(DescribePC()) : FString();
	FString Json;
	const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Json);
	Writer->WriteObjectStart();
	Writer->WriteValue(TEXT("kind"), Kind);
	Writer->WriteValue(TEXT("text"), Clean);
	if (Log.IsEmpty())
	{
		Writer->WriteNull(TEXT("log"));
	}
	else
	{
		Writer->WriteValue(TEXT("log"), Log);
	}
	Writer->WriteObjectEnd();
	Writer->Close();

	bSendingFeedback = true;
	Online->Post(TEXT("/v1/feedback"), Json, [Weak = MakeWeakObjectPtr(this)](int32 Status, const TSharedPtr<FJsonObject>&)
	{
		if (AJRPGMuscleDome* Self = Weak.Get())
		{
			Self->bSendingFeedback = false;
			MD_LOG(Log, TEXT("MuscleDome: feedback enviado (HTTP %d)."), Status);
			Self->CallOpenMenu(FString::Printf(TEXT("feedbackSent('%s')"), Status == 200 ? TEXT("ok") : Status == 429 ? TEXT("wait") : Status == 400 ? TEXT("short") : TEXT("offline")));
		}
	});
}

void AJRPGMuscleDome::FetchRanks(const FString& Board)
{
	if (!IsOnline() || (Board != TEXT("all") && !FindCourse(FName(*Board))))
	{
		return;
	}
	Online->Get(TEXT("/v1/scores"), TEXT("course=") + Board.ToLower(), [Weak = MakeWeakObjectPtr(this), Board](int32 Status, const TSharedPtr<FJsonObject>& Body)
	{
		AJRPGMuscleDome* Self = Weak.Get();
		if (!Self)
		{
			return;
		}
		// Campo a campo, e não o JSON inteiro: nada do que vem de fora entra na página como código
		auto RowJS = [](const TSharedPtr<FJsonObject>& Row)
		{
			auto Text = [&Row](const TCHAR* Field)
			{
				FString Value;
				Row->TryGetStringField(Field, Value);
				return JRPGWebUI::ToJSStringLiteral(Value.Left(16));
			};
			auto Number = [&Row](const TCHAR* Field)
			{
				int32 Value = 0;
				Row->TryGetNumberField(Field, Value);
				return Value;
			};
			bool bMine = false;
			Row->TryGetBoolField(TEXT("mine"), bMine);
			return FString::Printf(TEXT("{course:%s,fighter:%s,name:%s,points:%d,time:%d,hits:%d,rounds:%d,place:%d,mine:%s}"), *Text(TEXT("course")), *Text(TEXT("fighter")),
				*Text(TEXT("name")), Number(TEXT("points")), Number(TEXT("time")), Number(TEXT("hits")), Number(TEXT("rounds")), Number(TEXT("place")),
				bMine ? TEXT("true") : TEXT("false"));
		};
		FString Answer = TEXT("null");
		const TArray<TSharedPtr<FJsonValue>>* Top = nullptr;
		if (Status == 200 && Body->TryGetArrayField(TEXT("top"), Top))
		{
			TArray<FString> Rows;
			for (const TSharedPtr<FJsonValue>& Value : *Top)
			{
				const TSharedPtr<FJsonObject>* Row = nullptr;
				if (Value.IsValid() && Value->TryGetObject(Row))
				{
					Rows.Add(RowJS(*Row));
				}
			}
			const TSharedPtr<FJsonObject>* Me = nullptr;
			Answer = FString::Printf(TEXT("{top:[%s],me:%s}"), *FString::Join(Rows, TEXT(",")), Body->TryGetObjectField(TEXT("me"), Me) ? *RowJS(*Me) : TEXT("null"));
		}
		Self->CallOpenMenu(FString::Printf(TEXT("onlineRanks(%s,%s)"), *JRPGWebUI::ToJSStringLiteral(Board), *Answer));
	});
}

// ---------------------------------------------------------------------------------------------
// Opções: volume, qualidade e tela
// ---------------------------------------------------------------------------------------------

// As resoluções do monitor, da menor para a maior, sem repetir; a atual entra mesmo fora da lista
static TArray<FIntPoint> ListResolutions(const FIntPoint& Current)
{
	TArray<FIntPoint> List;
	UKismetSystemLibrary::GetSupportedFullscreenResolutions(List);
	List.AddUnique(Current);
	List.Sort([](const FIntPoint& A, const FIntPoint& B) { return A.X != B.X ? A.X < B.X : A.Y < B.Y; });
	TArray<FIntPoint> Out;
	for (const FIntPoint& Size : List)
	{
		Out.AddUnique(Size);
	}
	return Out;
}

FString AJRPGMuscleDome::BuildSettingsJS() const
{
	const UGameUserSettings* Settings = GEngine ? GEngine->GetGameUserSettings() : nullptr;
	const UGameInstance* GI = GetGameInstance();
	const UAudioSubsystem* Audio = GI ? GI->GetSubsystem<UAudioSubsystem>() : nullptr;
	if (!Settings || !Audio)
	{
		return TEXT("null");
	}
	auto SizeText = [](const FIntPoint& Size) { return FString::Printf(TEXT("%dx%d"), Size.X, Size.Y); };
	const FIntPoint Current = Settings->GetScreenResolution();
	TArray<FString> Sizes;
	for (const FIntPoint& Size : ListResolutions(Current))
	{
		Sizes.Add(FString::Printf(TEXT("'%s'"), *SizeText(Size)));
	}
	return FString::Printf(TEXT("{quality:%d,res:'%s',resList:[%s],desktop:'%s',mode:%d,master:%d,music:%d,sfx:%d}"),
		GIsEditor ? Scalability::GetQualityLevels().GetSingleQualityLevel() : Settings->GetOverallScalabilityLevel(),
		*SizeText(Current), *FString::Join(Sizes, TEXT(",")), *SizeText(Settings->GetDesktopResolution()),
		static_cast<int32>(Settings->GetFullscreenMode()), FMath::RoundToInt(Audio->GetMasterVolume() * 100.0f),
		FMath::RoundToInt(Audio->GetMusicVolume() * 100.0f), FMath::RoundToInt(Audio->GetSFXVolume() * 100.0f));
}

void AJRPGMuscleDome::ApplySetting(const FString& Name, const FString& Value)
{
	UGameUserSettings* Settings = GEngine ? GEngine->GetGameUserSettings() : nullptr;
	const UGameInstance* GI = GetGameInstance();
	UAudioSubsystem* Audio = GI ? GI->GetSubsystem<UAudioSubsystem>() : nullptr;
	int32 Number = 0;
	const bool bNumber = ParseIndex(Value, Number);
	FString SizeText, ModeText, WidthText, HeightText;
	int32 Mode = 0;
	FIntPoint Size = FIntPoint::ZeroValue;

	if (Audio && bNumber && Number <= 100 && (Name == TEXT("master") || Name == TEXT("music") || Name == TEXT("sfx")))
	{
		const float Volume = Number / 100.0f;
		if (Name == TEXT("master"))
		{
			Audio->SetMasterVolume(Volume);
		}
		else if (Name == TEXT("music"))
		{
			Audio->SetMusicVolume(Volume);
		}
		else
		{
			Audio->SetSFXVolume(Volume);
		}
		return;
	}
	if (Settings && bNumber && Number <= 3 && Name == TEXT("quality"))
	{
		if (GIsEditor)
		{
			// No PIE a qualidade é a do editor inteiro: muda só durante o play (o EndPlay a devolve) e não é gravada
			Scalability::FQualityLevels Levels = Scalability::GetQualityLevels();
			if (!EditorQuality.IsSet())
			{
				EditorQuality = Levels;
			}
			Levels.SetFromSingleQualityLevel(Number);
			Scalability::SetQualityLevels(Levels);
			return;
		}
		Settings->SetOverallScalabilityLevel(Number);
		Settings->ApplyNonResolutionSettings();
		Settings->SaveSettings();
		return;
	}
	if (Settings && Name == TEXT("display") && Value.Split(TEXT(":"), &SizeText, &ModeText) && ParseIndex(ModeText, Mode) && Mode < EWindowMode::NumWindowModes
		&& SizeText.Split(TEXT("x"), &WidthText, &HeightText) && ParseIndex(WidthText, Size.X) && ParseIndex(HeightText, Size.Y)
		&& ListResolutions(Settings->GetScreenResolution()).Contains(Size))
	{
		if (GIsEditor)
		{
			MD_LOG(Warning, TEXT("MuscleDome: a resolução e o modo de tela não mudam no PIE; teste no Standalone Game ou no jogo empacotado."));
		}
		else
		{
			// A janela cheia usa sempre a resolução da área de trabalho
			Settings->SetFullscreenMode(EWindowMode::ConvertIntToWindowMode(Mode));
			Settings->SetScreenResolution(Mode == EWindowMode::WindowedFullscreen ? Settings->GetDesktopResolution() : Size);
			Settings->ApplyResolutionSettings(false);
			Settings->SaveSettings();
		}
		// O que ficou valendo volta para a tela
		if (UWebUISubsystem* WebUI = GI ? GI->GetSubsystem<UWebUISubsystem>() : nullptr)
		{
			WebUI->CallMuscleDome(FString::Printf(TEXT("setSettings(%s)"), *BuildSettingsJS()));
		}
		return;
	}
	MD_LOG(Warning, TEXT("MuscleDome: opção '%s' = '%s' recusada."), *Name, *Value);
}

void AJRPGMuscleDome::SaveLanguage(const FString& Code)
{
	// Um código curto de idioma ('en', 'pt', 'pt-br'): nada mais entra no save
	bool bValid = Code.Len() >= 2 && Code.Len() <= 8;
	for (const TCHAR C : Code)
	{
		bValid &= FChar::IsAlpha(C) || C == TEXT('-') || C == TEXT('_');
	}
	if (!bValid || !Save)
	{
		MD_LOG(Warning, TEXT("MuscleDome: idioma '%s' recusado."), *Code);
		return;
	}
	if (Save->Language != Code)
	{
		Save->Language = Code;
		Save->Write();
	}
}

TArray<FJRPGMuscleDomeRank> AJRPGMuscleDome::GetRanks() const
{
	return Save ? Save->Ranks : TArray<FJRPGMuscleDomeRank>();
}

int32 AJRPGMuscleDome::GetCourseMaxPoints(FName CourseKey, int32 AtLeastRounds) const
{
	const FJRPGMuscleDomeCourse* Course = FindCourse(CourseKey);
	if (!Course)
	{
		return 0;
	}
	const bool bInfinity = Course->Kind == EJRPGMuscleDomeCourseKind::Infinity;
	// Cada round com todos os bônus no máximo, mais o bônus do fim com o HP cheio
	const int64 Top = 100 + SpeedBonus + HealthBonus + PerfectBonus + FMath::Max3(HyperBonus, SuperBonus, MiracleBonus) + HitBonus;
	int64 Sum = bInfinity ? 0 : static_cast<int64>(ClearBonus) * Course->ScoreMultiplier;
	for (int32 R = 1, CourseRounds = bInfinity ? FMath::Min(AtLeastRounds, MaxPlausibleRounds) : FMath::Max(AtLeastRounds, CountRounds(*Course)); R <= CourseRounds; ++R)
	{
		Sum += static_cast<int64>(RoundBase) * R * Course->ScoreMultiplier * Top / 100;
	}
	return static_cast<int32>(FMath::Min<int64>(Sum, MAX_int32));
}

int32 AJRPGMuscleDome::ScoreRound(int32 Turns, int32 HP, int32 MaxHP, int32 Taken) const
{
	const FJRPGMuscleDomeCourse& Course = RunCourse;
	const FJRPGMuscleDomePar* FighterPar = Course.Par.Find(Fighter);
	const int32 Par = FighterPar && FighterPar->Turns.IsValidIndex(Round - 1) ? FMath::Max(FighterPar->Turns[Round - 1], 1) : 1;
	const int64 Base = static_cast<int64>(RoundBase) * Round * Course.ScoreMultiplier;
	const int32 Speed = FMath::Clamp(SpeedBonus * (2 * Par - Turns) / (2 * Par), 0, SpeedBonus);
	const int32 Health = MaxHP > 0 ? HealthBonus * FMath::Clamp(HP, 0, MaxHP) / MaxHP : 0;
	const int32 Perfect = Taken <= 0 ? PerfectBonus : 0;
	const int32 Style = StyleBonusThisFight();
	const int32* CapPtr = HitCap.Find(Fighter);
	const int32 Cap = FMath::Max(CapPtr ? *CapPtr : 14, 1);
	const int32 Combo = BestComboThisFight();
	const int32 Hits = HitBonus * FMath::Min(Combo, Cap) / Cap;
	MD_LOG(Log, TEXT("MuscleDome: round %d — %d turnos (par %d) +%d%%, HP +%d%%, sem dano +%d%%, estilo +%d%%, %d hits +%d%%."),
		Round, Turns, Par, Speed, Health, Perfect, Style, Combo, Hits);
	return static_cast<int32>(FMath::Min<int64>(Base * (100 + Speed + Health + Perfect + Style + Hits) / 100, MAX_int32));
}

int32 AJRPGMuscleDome::BestComboThisFight() const
{
	const UGameInstance* GI = GetGameInstance();
	const UBattleSubsystem* Battle = GI ? GI->GetSubsystem<UBattleSubsystem>() : nullptr;
	if (!Battle)
	{
		return 0;
	}
	// ComboTotal: um por alvo no fim de cada ação; o SlotIndex é quem bateu
	int32 Best = 0;
	const TArray<FJRPGCombatant>& Combatants = Battle->GetCombatants();
	for (const FJRPGBattleEvent& Event : Battle->GetEventLog())
	{
		if (Event.Type == EJRPGBattleEventType::ComboTotal && Combatants.IsValidIndex(Event.SlotIndex)
			&& Combatants[Event.SlotIndex].Side == EJRPGBattleSide::Party)
		{
			Best = FMath::Max(Best, Event.Count);
		}
	}
	return Best;
}

int32 AJRPGMuscleDome::StyleBonusThisFight(const TCHAR** OutStyle) const
{
	const UGameInstance* GI = GetGameInstance();
	const UBattleSubsystem* Battle = GI ? GI->GetSubsystem<UBattleSubsystem>() : nullptr;
	const UDataTable* ArtsTable = UCoreSubsystem::ResolveDataTable(TEXT("DT_Arts"));
	if (!Battle || !ArtsTable)
	{
		return 0;
	}
	// A maior especial que o lado da party chegou a fazer (ArtRecognized), pelo Kind no DT_Arts
	int32 Best = 0;
	auto Take = [&Best, OutStyle](int32 Bonus, const TCHAR* Style)
	{
		if (Bonus > Best)
		{
			Best = Bonus;
			if (OutStyle)
			{
				*OutStyle = Style;
			}
		}
	};
	const TArray<FJRPGCombatant>& Combatants = Battle->GetCombatants();
	for (const FJRPGBattleEvent& Event : Battle->GetEventLog())
	{
		if (Event.Type != EJRPGBattleEventType::ArtRecognized || !Combatants.IsValidIndex(Event.SlotIndex)
			|| Combatants[Event.SlotIndex].Side != EJRPGBattleSide::Party)
		{
			continue;
		}
		if (const FJRPGArtData* Art = ArtsTable->FindRow<FJRPGArtData>(Event.ArtKey, TEXT("MuscleDomeScore"), false))
		{
			switch (Art->Kind)
			{
			case EJRPGArtKind::Hyper:   Take(HyperBonus, TEXT("hyper"));     break;
			case EJRPGArtKind::Super:   Take(SuperBonus, TEXT("super"));     break;
			case EJRPGArtKind::Miracle: Take(MiracleBonus, TEXT("miracle")); break;
			default: break;
			}
		}
	}
	return Best;
}

AJRPGBattleWaves* AJRPGMuscleDome::GetWaves() const
{
	return Waves ? Waves.Get() : OwnWaves.Get();
}

const FJRPGMuscleDomeCourse* AJRPGMuscleDome::FindCourse(FName Key) const
{
	return Courses.FindByPredicate([Key](const FJRPGMuscleDomeCourse& Course) { return Course.Key == Key; });
}

bool AJRPGMuscleDome::IsKnownFighter(FName Key) const
{
	return Fighters.Contains(Key);
}
