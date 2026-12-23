#include "MuscleDome/JRPGMuscleDomeDiary.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Misc/App.h"
#include "Misc/Base64.h"
#include "Misc/Compression.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace
{
	constexpr int32 MaxText = 200000;
	constexpr int32 MaxPrevious = 40000;
	// O Feedback.php do servidor recusa mais que isto
	constexpr int32 MaxBase64 = 24000;
	const TCHAR* const EndMark = TEXT("== fim da sessão ==");
}

FJRPGMuscleDomeDiary& FJRPGMuscleDomeDiary::Get()
{
	static FJRPGMuscleDomeDiary Diary;
	return Diary;
}

FString FJRPGMuscleDomeDiary::FilePath()
{
	return FPaths::ProjectSavedDir() / TEXT("MuscleDome/diary.txt");
}

void FJRPGMuscleDomeDiary::Start(const FString& Version)
{
	Previous.Reset();
	if (FFileHelper::LoadFileToString(Previous, *FilePath()))
	{
		if (!Previous.Contains(EndMark))
		{
			Previous += TEXT("== O JOGO FECHOU SEM TERMINAR A SESSÃO ==\n");
		}
		Previous.RightInline(MaxPrevious);
	}
	Text.Reset();
	IFileManager::Get().Delete(*FilePath(), false, true, true);
	Add(FString::Printf(TEXT("Muscle Dome %s, %s"), *Version, LexToString(FApp::GetBuildConfiguration())));
}

void FJRPGMuscleDomeDiary::Add(const FString& Line)
{
	const FString Entry = FDateTime::Now().ToString(TEXT("%H:%M:%S ")) + Line + TEXT("\n");
	Text += Entry;
	if (Text.Len() > MaxText)
	{
		Text.RightInline(MaxText / 2);
	}
	FFileHelper::SaveStringToFile(Entry, *FilePath(), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM, &IFileManager::Get(), FILEWRITE_Append);
}

void FJRPGMuscleDomeDiary::Finish()
{
	Add(EndMark);
}

FString FJRPGMuscleDomeDiary::MakeReport(const FString& PC) const
{
	FString Report = FString::Printf(TEXT("%s\n\n== sessão anterior ==\n%s\n== esta sessão ==\n%s"), *PC, *Previous, *Text);
	// Nada daqui deveria ter o nome do Windows (um caminho C:\Users\...), mas ele nunca pode sair
	const FString User = FPlatformProcess::UserName(false);
	if (User.Len() >= 3)
	{
		Report.ReplaceInline(*User, TEXT("<user>"), ESearchCase::IgnoreCase);
	}
	for (int32 Keep = Report.Len(); Keep > 0; Keep = Keep * 3 / 4)
	{
		const FTCHARToUTF8 Utf8(*Report.Right(Keep));
		int32 Size = FCompression::CompressMemoryBound(NAME_Zlib, Utf8.Length());
		TArray<uint8> Packed;
		Packed.SetNumUninitialized(Size);
		if (!FCompression::CompressMemory(NAME_Zlib, Packed.GetData(), Size, Utf8.Get(), Utf8.Length()))
		{
			break;
		}
		Packed.SetNum(Size);
		FString Encoded = FBase64::Encode(Packed);
		if (Encoded.Len() <= MaxBase64)
		{
			return Encoded;
		}
	}
	return FString();
}
