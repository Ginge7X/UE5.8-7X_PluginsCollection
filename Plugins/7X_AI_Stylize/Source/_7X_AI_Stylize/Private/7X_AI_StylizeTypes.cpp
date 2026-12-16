#include "7X_AI_StylizeTypes.h"
#include "7X_AI_StylizeLog.h"

DEFINE_LOG_CATEGORY(Log7X_AIStylize);

namespace
{
	FString GetPresetEnglishKeywords(E7X_AIStylePreset Preset)
	{
		switch (Preset)
		{
		case E7X_AIStylePreset::Embroidery: return TEXT("silk embroidery, satin stitches, visible individual threads, woven textile");
		case E7X_AIStylePreset::Relief: return TEXT("sculpted bas relief, carved contours, shallow raised ornament");
		case E7X_AIStylePreset::Lacquer: return TEXT("carved cinnabar lacquer, layered red lacquerware, polished ridges");
		case E7X_AIStylePreset::GildedEmboss: return TEXT("gilded embossed ornament, gold leaf, pressed metal relief");
		case E7X_AIStylePreset::LayeredPaper: return TEXT("paper cut art, stacked paper sculpture, crisp layered edges");
		case E7X_AIStylePreset::Impasto:
			return TEXT("thick impasto oil painting, layered opaque pigment, broad palette-knife strokes, visible bristle marks, rich hand-mixed color, painterly surface relief without actual 3D depth");
		case E7X_AIStylePreset::Shinkai:
			return TEXT("Makoto Shinkai inspired Japanese animation background art, luminous anime color, crystal-clear light, delicate cloud and atmospheric color layering, clean detailed brushwork, bright transparent feeling");
		case E7X_AIStylePreset::AmericanComic:
			return TEXT("American comic book art, bold black ink contours, hard-edged cel shadows, halftone dots, graphic hatching, vivid primary colors, sharp hand-drawn highlights");
		case E7X_AIStylePreset::ToonJoJo:
		default:
			return TEXT("JoJo-inspired ink brush feel, bold varied-weight linework, hard-edged 2-3 step toon shading, parallel and cross-hatching, colored purple-blue shadows, flat watercolor fills, subtle paper grain");
		}
	}
}

namespace
{
	/** 保真约束的第 3 条：边缘要求，由生成模式和衔接方向决定。 */
	FString BuildEdgeClause(E7X_AIGenerationMode Mode, E7X_AITileAxis Axis)
	{
		switch (Mode)
		{
		case E7X_AIGenerationMode::TileBoth:
			return TEXT("3. 四方连续贴图：纹理必须可以上下、左右无缝平铺。左右边缘与上下边缘的图案和颜色必须连续衔接，边缘处不能出现边框、渐晕、变暗或颜色突变。\n\n");

		case E7X_AIGenerationMode::TileSingleAxis:
			if (Axis == E7X_AITileAxis::Horizontal)
			{
				return TEXT("3. 二方连续贴图（左右衔接）：左边缘与右边缘的图案和颜色必须连续衔接，纹理可以沿水平方向无缝平铺；画面上下两端不做衔接要求，保持自然完整即可，不能出现左右边框或边缘处的颜色突变。\n\n");
			}
			return TEXT("3. 二方连续贴图（上下衔接）：上边缘与下边缘的图案和颜色必须连续衔接，纹理可以沿垂直方向无缝平铺；画面左右两端不做衔接要求，保持自然完整即可，不能出现上下边框或边缘处的颜色突变。\n\n");

		case E7X_AIGenerationMode::Original:
		default:
			return TEXT("3. 这是一张普通图片的整体风格化：只转换画风，结果是一张完整的图；不要求四边相互衔接，不要为了拼接而拉伸、镜像或重复边缘处的图案。\n\n");
		}
	}

	/** 用途说明：由材质模式（以及是否平铺）决定。 */
	FString BuildUsageClause(E7X_AIMaterialMode MaterialMode, E7X_AIGenerationMode GenerationMode)
	{
		if (MaterialMode == E7X_AIMaterialMode::Decal)
		{
			FString Usage = TEXT(
				"【用途：贴花材质】\n"
				"用于裂纹、污渍、局部装饰，是一张可以单独叠加到其它表面上的图案：\n"
				"1. 只保留原图中的主体图案（裂纹、污渍、印花等），去掉背景；这一条优先于上面“不删除任何物体”的要求。\n"
				"2. 背景必须是纯白色，完全均匀，不带阴影、渐变、纹理、地面或环境光。禁止画透明预览用的棋盘格。主体和背景边界清晰，纸张等主体内部的浅色部分保持实心。保留源图中已有的表格和文字内容，不新增文字。\n");
			Usage += GenerationMode == E7X_AIGenerationMode::Original
				? TEXT("3. 主体图案完整地位于画面中部，四周留出空白，不能被画面边缘裁切；不要添加外框、底色块或装饰。\n\n")
				: TEXT("3. 图案在指定平铺方向上可以延伸到画面边缘，并必须与对侧连续；仅非平铺方向保留自然留白。不要添加外框、底色块或装饰。\n\n");
			return Usage;
		}

		if (GenerationMode == E7X_AIGenerationMode::Original)
		{
			return TEXT(
				"【用途：表面材质】\n"
				"用于地面、墙面或模型表面：整张图作为一整张贴图使用，画面保持完整，不要添加边框。\n\n");
		}

		return TEXT(
			"【用途：表面材质】\n"
			"用于地面、墙面或模型表面：整张图都是材质表面本身，纹理均匀铺满画面；"
			"不要出现整体明暗渐变、四角变暗、边框或大面积留白，否则平铺后会看到一块块明暗格子。\n\n");
	}
}

namespace _7X_AIStylizePrompt
{

FString GetGenerationModeDisplayName(E7X_AIGenerationMode Mode)
{
	switch (Mode)
	{
	case E7X_AIGenerationMode::TileBoth:		return TEXT("四方连续贴图");
	case E7X_AIGenerationMode::TileSingleAxis:	return TEXT("二方连续贴图");
	case E7X_AIGenerationMode::Original:
	default:										return TEXT("原图模式");
	}
}

FString GetGenerationModeDescription(E7X_AIGenerationMode Mode)
{
	switch (Mode)
	{
	case E7X_AIGenerationMode::TileBoth:
		return TEXT("上下、左右都能无缝平铺，适合地面、墙面等大面积重复的材质");
	case E7X_AIGenerationMode::TileSingleAxis:
		return TEXT("只在选定方向上无缝衔接，适合饰条、栏杆、腰带等单向重复的图案");
	case E7X_AIGenerationMode::Original:
	default:
		return TEXT("普通图片的整体风格化，不要求边缘衔接，适合单张插画、立绘、图标");
	}
}

FString GetTileAxisDisplayName(E7X_AITileAxis Axis)
{
	return Axis == E7X_AITileAxis::Vertical ? TEXT("上下衔接") : TEXT("左右衔接");
}

FString GetMaterialModeDisplayName(E7X_AIMaterialMode Mode)
{
	return Mode == E7X_AIMaterialMode::Decal ? TEXT("贴花材质") : TEXT("表面材质");
}

FString GetMaterialModeDescription(E7X_AIMaterialMode Mode)
{
	return Mode == E7X_AIMaterialMode::Decal
		? TEXT("半透明，可叠加到其它表面；用于裂纹、污渍、局部装饰")
		: TEXT("不透明，完整 PBR；用于地面、墙面和模型表面");
}

FString GetPresetDisplayName(E7X_AIStylePreset Preset)
{
	switch (Preset)
	{
	case E7X_AIStylePreset::Embroidery: return TEXT("刺绣");
	case E7X_AIStylePreset::Relief: return TEXT("浮雕");
	case E7X_AIStylePreset::Lacquer: return TEXT("雕漆 / 漆器");
	case E7X_AIStylePreset::GildedEmboss: return TEXT("鎏金压纹");
	case E7X_AIStylePreset::LayeredPaper: return TEXT("剪纸 / 层叠纸雕");
	case E7X_AIStylePreset::Impasto:		return TEXT("厚涂风");
	case E7X_AIStylePreset::Shinkai:		return TEXT("日式新海诚风");
	case E7X_AIStylePreset::AmericanComic:	return TEXT("美漫风");
	case E7X_AIStylePreset::ToonJoJo:
	default:									return TEXT("3渲2 · JoJo 笔触");
	}
}

FString GetPresetDescription(E7X_AIStylePreset Preset)
{
	switch (Preset)
	{
	case E7X_AIStylePreset::Embroidery: return TEXT("丝线针脚 · 缎面绣 · 可调线高与方向");
	case E7X_AIStylePreset::Relief: return TEXT("浅浮雕 · 凿刻轮廓 · 凹凸层次");
	case E7X_AIStylePreset::Lacquer: return TEXT("朱红漆层 · 雕刻纹路 · 光润漆面");
	case E7X_AIStylePreset::GildedEmboss: return TEXT("金箔质感 · 金属压纹 · 浮起花纹");
	case E7X_AIStylePreset::LayeredPaper: return TEXT("清晰剪边 · 叠层纸面 · 分层深度");
	case E7X_AIStylePreset::Impasto:		return TEXT("厚颜料堆叠 · 大笔触 · 丰富混色");
	case E7X_AIStylePreset::Shinkai:		return TEXT("清透光色 · 云海空气感 · 日式动画");
	case E7X_AIStylePreset::AmericanComic:	return TEXT("粗黑墨线 · 半调网点 · 高对比色块");
	case E7X_AIStylePreset::ToonJoJo:
	default:									return TEXT("硬边色阶 · 墨线排线 · 水彩平涂");
	}
}

FString GetPresetThumbnailFileName(E7X_AIStylePreset Preset)
{
	switch (Preset)
	{
	case E7X_AIStylePreset::Embroidery: return TEXT("006_SilkMothEmbroidery.png");
	case E7X_AIStylePreset::Relief: return TEXT("007_IvorySeahorseRelief.png");
	case E7X_AIStylePreset::Lacquer: return TEXT("008_CinnabarPeonyLacquer.png");
	case E7X_AIStylePreset::GildedEmboss: return TEXT("009_GoldenSunEmboss.png");
	case E7X_AIStylePreset::LayeredPaper: return TEXT("010_BlueMountainPaperCut.png");
	case E7X_AIStylePreset::Impasto:		return TEXT("Impasto.png");
	case E7X_AIStylePreset::Shinkai:		return TEXT("Shinkai.png");
	case E7X_AIStylePreset::AmericanComic:	return TEXT("AmericanComic.png");
	case E7X_AIStylePreset::ToonJoJo:
	default:									return TEXT("ToonJoJo.png");
	}
}

FString GetPresetClause(E7X_AIStylePreset Preset)
{
	switch (Preset)
	{
	case E7X_AIStylePreset::Embroidery:
		return TEXT("【刺绣工艺】\n把输入主体制作成具有明显厚度的真实立体刺绣绣片。主体被密集、可辨认的丝线针脚完全填满；浅色区域同样有清晰纤维和长短针脚，绝不是光滑平涂。按各色块形状改变绣线走向，圆鼓的缎面填充、粗厚包边、黑色轮廓绞线都高出底面，深色线不能变成凹槽。针脚之间有细密缝隙、接触暗部与丝光，宏观厚度、边缘圆角和微观纤维都清楚可见。保持输入图案、比例与轮廓。正面近摄工艺质感，允许针脚自身的微小遮蔽与高光；不添加绣框、针、手、展示场景或主体外投影。raised padded embroidered patch, dense individual silk stitches, thick raised dark border, tactile thread volume, not a flat printed illustration.");
	case E7X_AIStylePreset::Relief:
		return TEXT("【浮雕工艺】\n把原图主体雕成象牙白石膏或砂岩的立体浮雕。主体明显高出底板，轮廓厚而圆润，具有多级高低面、可辨认的斜切侧壁和深刻凹槽。局部细刻痕、圆角高光与凹部接触遮蔽表现实在的雕刻厚度，不能只是把原图转成灰白色插画。保留图案布局，以真实雕刻材质为准转换颜色。正视正交近景，允许雕刻内部的立体明暗，不画场景和主体外的落地影。sculpted ivory bas relief, pronounced raised forms, beveled edges, recessed cavities, tangible thickness.");
	case E7X_AIStylePreset::Lacquer:
		return TEXT("【雕漆 / 漆器工艺】\n把原图图案深雕成厚重的朱红剔红漆器表面。主体为高起的饱满雕刻，底层深暗红，层层漆皮的切面、细密回纹凹槽和圆润抛光脊线清楚，雕刻内部有明显层高、接触暗部和光润漆光，不能只覆盖红色滤镜或画平面花纹。保留输入图案和构图，不添加器皿形状、展示台或环境。正视正交雕漆纹理。deep carved cinnabar lacquer, thick stacked lacquer cross sections, polished raised ridges, deep red recessed carving.");
	case E7X_AIStylePreset::GildedEmboss:
		return TEXT("【鎏金压纹工艺】\n把输入纹样锤揲成明显凸起的鎏金金属浮雕。高起金色纹样有厚实圆角、清楚的压印侧壁，低处为暗金凹面；金箔微皱、锤痕、狭窄金属高光和凹槽遮蔽共同表现雕塑般体积。不能只是平面的黄色线稿或金色印刷。保持原图案位置与轮廓，不附加太阳、徽章或其它主体，不画环境倒影、大面积纯白反光、外框或场景。正视正交金属纹理。high relief gilded embossing, sculpted gold volume, raised beveled metal edges, recessed shadowed cavities.");
	case E7X_AIStylePreset::LayeredPaper:
		return TEXT("【剪纸 / 层叠纸雕工艺】\n把原图转译成具有明显纵深的多层彩纸雕塑。保留主体和色块布局，不同部分用独立纸层搭建，清楚可数的厚纸截面、堆叠侧壁、镂空间隙和层间接触阴影使高低关系一目了然。各纸层哑光、有细纤维，纸面干净；不能做成平面矢量图、单张剪纸或渐变插画。正视正交近景，允许层内凹槽和纸层之间的遮蔽，不加相框、场景和主体外落地影。stacked dimensional paper sculpture, visibly thick cut edges, separated raised paper layers, deep interlayer occlusion.");
	case E7X_AIStylePreset::Impasto:
		return TEXT(
			"【厚涂风格】\n"
			"1. 将输入图片转换为手绘厚涂风颜色贴图。以不透明颜料的厚堆、叠色和刮刀色块塑造画面，保留 2~4 个概括的明暗色阶，不使用摄影级光照、镜面反射或厚重环境光遮蔽。\n"
			"2. 使用明显的宽笔刷、短笔触与颜料堆叠痕迹，笔锋有急缓、宽窄和方向变化；大面积用放松的大笔触，结构与图案边缘用收紧的小笔触。\n"
			"3. 色块之间可以有有限的混色和干笔扫色，但不能糊成喷枪渐变。保留清晰的图案边界，暗部使用同色系偏冷的浓郁颜色，亮部使用厚而明亮的颜料笔触。\n"
			"4. 保留温暖、明亮、略高的色彩饱和度与丰富但克制的手调颜色变化。颜料厚度只表现为 2D 笔痕和色彩，不产生真实浮雕、凹凸投影或立体厚度。");

	case E7X_AIStylePreset::Shinkai:
		return TEXT(
			"【日式新海诚风格】\n"
			"1. 将输入图片转换为新海诚式日式动画美术风颜色贴图。去掉摄影级高光、镜面反射和厚重环境光遮蔽，用清透的动画光色、概括的明暗色阶和细腻手绘色层表现体积。\n"
			"2. 色彩清澈明亮，天空蓝、青绿、淡紫与暖金色协调统一；亮部通透，暗部偏蓝紫而非脏黑，整体饱和度略高于原图但不荧光。\n"
			"3. 保留干净细致的日式动画勾线与柔和笔触，局部加入轻盈的云气感、空气透视和细腻光色晕染；色块边界清楚，不能将原图案溶化成无序渐变。\n"
			"4. 可以绘制画面内已经存在的云、植物、金属或玻璃等材质的手绘反光特征，但不能添加原图没有的光束、太阳、粒子、文字或其他物体。");

	case E7X_AIStylePreset::AmericanComic:
		return TEXT(
			"【美漫风格】\n"
			"1. 将输入图片转换为美式漫画风颜色贴图。去掉真实光照、摄影级高光、镜面反射与厚重环境光遮蔽，改成高对比平涂色块和 2~3 个硬边明暗色阶。\n"
			"2. 使用粗细变化明显的黑色墨线，外轮廓粗、内部结构线细；暗部加入跟随形体或图案走向的排线、交叉排线和短促墨笔，亮部用锐利的白色高光形状。\n"
			"3. 在暗部或局部色块中加入规则但有手绘变化的半调网点，网点尺寸和密度克制，不能覆盖或破坏原图的小图案与轮廓。\n"
			"4. 使用明快的原色与互补色对比，饱和度略高于原图；阴影使用深蓝、紫色或同色系深色，不用大面积脏灰。不要添加速度线、爆炸框、拟声词、对话框或原图没有的装饰。");

	case E7X_AIStylePreset::ToonJoJo:
	default:
		return TEXT(
			"【3渲2 · JoJo 式硬朗墨线笔触 × 水彩平涂】\n"
			"1. 将输入图片转换为「3渲2」手绘风格颜色贴图。去掉真实光照、摄影级高光、镜面反射与厚重环境光遮蔽，改为硬边明暗色阶：每个色块最多 2~3 阶（基色 / 暗部 / 亮部），暗部是带锐角与锯齿边缘的块面，不用柔和渐变。\n"
			"2. 阴影不用黑色或灰色压暗，而用同色系偏冷、偏紫或偏蓝的高饱和彩色阴影；亮部用留白或提亮的锐利短笔触表示。\n"
			"3. 勾线用粗细变化的墨线：外轮廓粗、内部结构线细，线条带有手绘的轻微抖动感，干净利落不毛躁。暗部和转折处加入平行排线与交叉排线，排线方向跟随形体或图案走向，亮部保持大块留白。\n"
			"4. 以水彩平涂色块为底，色块边缘有轻微晕染和纸纹理；笔触松紧有变化，大面积处放松，结构处收紧。颜色明亮，饱和度略高于原图，色相与原图一致；相邻色块可轻微互补色碰撞，但颜色分区位置不变。");
	}
}

FString BuildStylePrompt(E7X_AIStylePreset Preset, const FString& ExtraPrompt)
{
	// 旧的两参数写法保持原有行为：四方连续 + 表面材质。
	return BuildStylePrompt(Preset, ExtraPrompt,
		E7X_AIGenerationMode::TileBoth, E7X_AITileAxis::Horizontal, E7X_AIMaterialMode::Surface);
}

FString BuildStylePrompt(E7X_AIStylePreset Preset, const FString& ExtraPrompt,
	E7X_AIGenerationMode GenerationMode, E7X_AITileAxis TileAxis, E7X_AIMaterialMode MaterialMode)
{
	FString Prompt;
	const bool bCraft = Preset >= E7X_AIStylePreset::Embroidery && Preset < E7X_AIStylePreset::Count;
	Prompt += bCraft
		? TEXT("将输入图案制作成所选工艺的有厚度、有凹凸层次的材质纹理。输出仍是一张正视正交贴图，但主体必须呈现真实可触摸的隆起与工艺细节。\n\n")
		: TEXT("将输入图片转换为所选风格的 2D 手绘颜色贴图，输出可直接用于 3D 模型的平面纹理。\n\n");
	Prompt += TEXT("【结构与保真】\n");
	Prompt += TEXT("1. 严格保留原图的构图、图案位置、比例与颜色分区；不新增、不删除任何物体，不改变主体形状、轮廓走向和色块之间的相邻关系。工艺预设可按其要求转换材质颜色。\n");
	Prompt += bCraft
		? TEXT("2. 正面正交视角，工艺自身的浮起边缘、局部高光、凹槽与层间接触遮蔽必须清楚；禁止透视场景、主体外投影、背景渐变、地面阴影、文字、水印、签名或拼贴网格。工艺内部的立体明暗不受禁止背景阴影的限制。\n")
		: TEXT("2. 最终图像必须是正视角平面纹理，不包含透视、立体投影、地面阴影、边框、文字、水印、签名或拼贴网格。\n");
	Prompt += BuildEdgeClause(GenerationMode, TileAxis);
	Prompt += GetPresetClause(Preset);
	Prompt += TEXT("\n\n");
	Prompt += BuildUsageClause(MaterialMode, GenerationMode);

	const FString TrimmedExtra = ExtraPrompt.TrimStartAndEnd();
	if (!TrimmedExtra.IsEmpty())
	{
		Prompt += TEXT("【用户追加要求】\n");
		Prompt += TrimmedExtra;
	}

	Prompt += bCraft
		? TEXT("\n\nStyle keywords: tactile dimensional craft material, strong visible relief and thickness, orthographic front view texture, preserve original design, ")
		: TEXT("\n\nStyle keywords: stylized 3D-to-2D hand-painted game texture, preserve original composition and color regions, clean flat UV texture, ");
	// 原图模式不提“无缝”，避免模型为了拼接口而改动画面边缘。
	if (GenerationMode == E7X_AIGenerationMode::Original)
	{
		Prompt += TEXT("single complete image");
	}
	else if (GenerationMode == E7X_AIGenerationMode::TileBoth)
	{
		Prompt += TEXT("seamless tileable texture, seamless horizontal and vertical edges");
	}
	else
	{
		Prompt += TileAxis == E7X_AITileAxis::Horizontal
			? TEXT("seamless horizontally only, match left and right edges")
			: TEXT("seamless vertically only, match top and bottom edges");
	}
	Prompt += TEXT(", ");
	Prompt += GetPresetEnglishKeywords(Preset);
	Prompt += bCraft
		? TEXT(", soft material highlights and local contact occlusion, no external cast shadow, no perspective, no text, no watermark.")
		: TEXT(", no photoreal lighting, no perspective, no text, no watermark.");
	return Prompt;
}

void ApplyPresetDefaults(E7X_AIStylePreset Preset, F7X_AIStylizeRequest& Request)
{
	Request.StylePreset = Preset;
	Request.NormalStrength = 1.6f;
	Request.RoughnessBase = 0.62f;
	Request.Metallic = 0.0f;
	Request.DepthAmount = 0.025f;
	Request.HeightContrast = 1.0f;
	Request.StitchDensity = 100.0f;
	Request.ThreadHeight = 0.25f;
	Request.StitchAngle = 45.0f;
	Request.PaperLayerCount = 6.0f;
	switch (Preset)
	{
	case E7X_AIStylePreset::Embroidery: Request.NormalStrength = 2.2f; Request.RoughnessBase = 0.72f; break;
	case E7X_AIStylePreset::Relief: Request.NormalStrength = 3.0f; Request.RoughnessBase = 0.78f; Request.DepthAmount = 0.04f; Request.HeightContrast = 1.5f; break;
	case E7X_AIStylePreset::Lacquer: Request.NormalStrength = 2.0f; Request.RoughnessBase = 0.18f; break;
	case E7X_AIStylePreset::GildedEmboss: Request.NormalStrength = 2.8f; Request.RoughnessBase = 0.3f; Request.Metallic = 1.0f; break;
	case E7X_AIStylePreset::LayeredPaper: Request.NormalStrength = 2.0f; Request.RoughnessBase = 0.9f; Request.DepthAmount = 0.04f; break;
	default: break;
	}
}

FString BuildPBRAtlasPrompt()
{
	FString Prompt;
	Prompt += TEXT("参考输入的手绘风格颜色贴图，输出一张严格的 2x2 等分网格图集，四个象限依次为：\n");
	Prompt += TEXT("左上 = 切线空间法线贴图（Normal，整体偏紫蓝色 RGB，平坦区域为 #8080FF）；\n");
	Prompt += TEXT("右上 = 粗糙度贴图（Roughness，纯灰度，越亮越粗糙）；\n");
	Prompt += TEXT("左下 = 金属度贴图（Metallic，纯灰度，越亮越金属）；\n");
	Prompt += TEXT("右下 = 环境光遮蔽贴图（AO，纯灰度，凹槽处偏暗）。\n");
	Prompt += TEXT("要求：每个象限都要填满自己的区域，四张图保持与原图同构的图案与细节走向；");
	Prompt += TEXT("不要出现文字、标签、箭头、边框、分隔线、渐变过渡或跨象限的内容；四个象限之间是硬边界。\n");
	Prompt += TEXT("Output a single 2x2 texture atlas: normal map, roughness map, metallic map, ambient occlusion map. No text, no labels, no borders.");
	return Prompt;
}

}
