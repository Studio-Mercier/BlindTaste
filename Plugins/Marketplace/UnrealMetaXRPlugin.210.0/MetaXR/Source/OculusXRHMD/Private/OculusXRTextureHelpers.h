// @lint-ignore-every LICENSELINT
// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once
#include "OculusXRHMDPrivate.h"

#if OCULUS_HMD_SUPPORTED_PLATFORMS
#include "RHI.h"
#include "RendererInterface.h"
#include "RenderGraphFwd.h"

namespace OculusXRHMD
{
	enum class ETextureType
	{
		Texture2D,
		Texture2DArray,
		TextureCube,
	};

	OCULUSXRHMD_API void CopyTexture_RenderThread(FRHICommandListImmediate& RHICmdList, IRendererModule* RendererModule, FRHITexture* DstTexture, FRHITexture* SrcTexture, FStaticFeatureLevel FeatureLevel, bool bUsingVulkan, FIntRect DstRect = FIntRect(), FIntRect SrcRect = FIntRect(), bool bAlphaPremultiply = false, bool bNoAlphaWrite = false, bool bInvertY = true, bool sRGBSource = false, bool bInvertAlpha = false);

	OCULUSXRHMD_API void AddInvertTextureAlphaPass(FRDGBuilder& GraphBuilder, FRDGTextureRef Texture, FRDGTextureRef TempTexture, const FIntRect& ViewportRect, FStaticFeatureLevel FeatureLevel, FStaticShaderPlatform ShaderPlatform);

} // namespace OculusXRHMD

#endif // OCULUS_HMD_SUPPORTED_PLATFORMS
