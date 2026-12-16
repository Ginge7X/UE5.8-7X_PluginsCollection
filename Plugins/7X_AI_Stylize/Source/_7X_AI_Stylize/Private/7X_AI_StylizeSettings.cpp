#include "7X_AI_StylizeSettings.h"

U7X_AI_StylizeSettings::U7X_AI_StylizeSettings()
{
	CategoryName = TEXT("Plugins");
	SectionName = TEXT("7X AI 贴图风格化");
}

FString U7X_AI_StylizeSettings::GetSanitizedBaseUrl() const
{
	FString Url = ApiBaseUrl;
	Url.TrimStartAndEndInline();
	while (Url.EndsWith(TEXT("/")))
	{
		Url.LeftChopInline(1);
	}
	return Url;
}
