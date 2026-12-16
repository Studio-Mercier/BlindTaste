// @lint-ignore-every LICENSELINT
// Copyright Epic Games, Inc. All Rights Reserved.

#include "OculusXRHMDPrivate.h"
#include "RHICommandList.h"
#include "RenderingThread.h"

namespace OculusXRHMD
{

	//-------------------------------------------------------------------------------------------------
	// Utility functions
	//-------------------------------------------------------------------------------------------------

	// TODO: Change in case of parallel game threads
	bool InGameThread()
	{
		if (GIsGameThreadIdInitialized)
		{
			return FPlatformTLS::GetCurrentThreadId() == GGameThreadId;
		}
		else
		{
			return true;
		}
	}

	bool InRenderThread()
	{
#if UE_VERSION_OLDER_THAN(5, 5, 0)
		if (GIsThreadedRendering && !GIsRenderingThreadSuspended.Load(EMemoryOrder::Relaxed))
#else
		if (GIsThreadedRendering)
#endif
		{
			return IsInParallelRenderingThread();
		}
		else
		{
			return InGameThread();
		}
	}

	// TODO: Change in case of parallel RHI threads
	bool InRHIThread()
	{
#if UE_VERSION_OLDER_THAN(5, 5, 0)
		if (GIsThreadedRendering && !GIsRenderingThreadSuspended.Load(EMemoryOrder::Relaxed))
#else
		if (GIsThreadedRendering)
#endif
		{
			if (IsRHIThreadRunning())
			{
				if (IsInRHIThread())
				{
					return true;
				}

				if (IsInParallelRenderingThread())
				{
					return GetImmediateCommandList_ForRenderCommand().Bypass();
				}

				return false;
			}
			else
			{
				return IsInParallelRenderingThread();
			}
		}
		else
		{
			return InGameThread();
		}
	}

	bool InRenderThread(FRHICommandListImmediate& RHICmdList)
	{
		return RHICmdList.Bypass() || RHICmdList.IsTopOfPipe();
	}

	bool InRHIThread(FRHICommandListImmediate& RHICmdList)
	{
		return RHICmdList.IsBottomOfPipe();
	}

} // namespace OculusXRHMD
