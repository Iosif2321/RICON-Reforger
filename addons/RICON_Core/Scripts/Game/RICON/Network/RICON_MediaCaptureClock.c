//! Trusted provider's correlation of a capture frame to local and server monotonic clocks.
class RICON_MediaCaptureAnchor
{
	ref RICON_MediaStreamBinding m_Binding;
	string m_sTimebaseId;
	int m_iMappingRevision;
	int m_iFirstSampleIndex, m_iSampleRateHz;
	int m_iCaptureAnchorLocalMs, m_iCaptureAnchorSubUs;
	int m_iClockAnchorLocalMs, m_iClockAnchorServerMs;
	int m_iValidFromLocalMs, m_iValidUntilLocalMs;
	int m_iMaxMappingErrorUs, m_iMaxCaptureErrorUs, m_iMaxDriftPpm;

	bool SameAnchor(RICON_MediaCaptureAnchor other)
	{
		if (!other || !m_Binding || !m_Binding.Same(other.m_Binding)) return false;
		return m_sTimebaseId == other.m_sTimebaseId && m_iMappingRevision == other.m_iMappingRevision
			&& m_iFirstSampleIndex == other.m_iFirstSampleIndex && m_iSampleRateHz == other.m_iSampleRateHz
			&& m_iCaptureAnchorLocalMs == other.m_iCaptureAnchorLocalMs && m_iCaptureAnchorSubUs == other.m_iCaptureAnchorSubUs
			&& m_iClockAnchorLocalMs == other.m_iClockAnchorLocalMs && m_iClockAnchorServerMs == other.m_iClockAnchorServerMs
			&& m_iValidFromLocalMs == other.m_iValidFromLocalMs && m_iValidUntilLocalMs == other.m_iValidUntilLocalMs
			&& m_iMaxMappingErrorUs == other.m_iMaxMappingErrorUs && m_iMaxCaptureErrorUs == other.m_iMaxCaptureErrorUs
			&& m_iMaxDriftPpm == other.m_iMaxDriftPpm;
	}

	RICON_MediaCaptureAnchor CloneAnchor()
	{
		RICON_MediaCaptureAnchor copy = new RICON_MediaCaptureAnchor();
		if (m_Binding) copy.m_Binding = m_Binding.CloneBinding();
		copy.m_sTimebaseId = m_sTimebaseId;
		copy.m_iMappingRevision = m_iMappingRevision;
		copy.m_iFirstSampleIndex = m_iFirstSampleIndex;
		copy.m_iSampleRateHz = m_iSampleRateHz;
		copy.m_iCaptureAnchorLocalMs = m_iCaptureAnchorLocalMs;
		copy.m_iCaptureAnchorSubUs = m_iCaptureAnchorSubUs;
		copy.m_iClockAnchorLocalMs = m_iClockAnchorLocalMs;
		copy.m_iClockAnchorServerMs = m_iClockAnchorServerMs;
		copy.m_iValidFromLocalMs = m_iValidFromLocalMs;
		copy.m_iValidUntilLocalMs = m_iValidUntilLocalMs;
		copy.m_iMaxMappingErrorUs = m_iMaxMappingErrorUs;
		copy.m_iMaxCaptureErrorUs = m_iMaxCaptureErrorUs;
		copy.m_iMaxDriftPpm = m_iMaxDriftPpm;
		return copy;
	}
}

//! The closed server-time bound covers the first frame through the exclusive end of the block.
class RICON_MediaCaptureEnvelope
{
	ref RICON_MediaStreamBinding m_Binding;
	string m_sTimebaseId;
	int m_iMappingRevision;
	int m_iFirstSampleIndex, m_iSampleCount;
	int m_iLowerMs, m_iLowerSubUs, m_iUpperMs, m_iUpperSubUs;

	RICON_MediaCaptureEnvelope CloneEnvelope()
	{
		RICON_MediaCaptureEnvelope copy = new RICON_MediaCaptureEnvelope();
		if (m_Binding) copy.m_Binding = m_Binding.CloneBinding();
		copy.m_sTimebaseId = m_sTimebaseId;
		copy.m_iMappingRevision = m_iMappingRevision;
		copy.m_iFirstSampleIndex = m_iFirstSampleIndex;
		copy.m_iSampleCount = m_iSampleCount;
		copy.m_iLowerMs = m_iLowerMs;
		copy.m_iLowerSubUs = m_iLowerSubUs;
		copy.m_iUpperMs = m_iUpperMs;
		copy.m_iUpperSubUs = m_iUpperSubUs;
		return copy;
	}

	bool Matches(RICON_MediaStreamBinding binding, int firstSampleIndex, int sampleCount)
	{
		return m_Binding && m_Binding.Same(binding) && m_iFirstSampleIndex == firstSampleIndex && m_iSampleCount == sampleCount;
	}

	bool SameEnvelope(RICON_MediaCaptureEnvelope other)
	{
		if (!other || !Matches(other.m_Binding, other.m_iFirstSampleIndex, other.m_iSampleCount)) return false;
		if (m_sTimebaseId != other.m_sTimebaseId || m_iMappingRevision != other.m_iMappingRevision) return false;
		return m_iLowerMs == other.m_iLowerMs && m_iLowerSubUs == other.m_iLowerSubUs
			&& m_iUpperMs == other.m_iUpperMs && m_iUpperSubUs == other.m_iUpperSubUs;
	}
}

class RICON_MediaCaptureClock
{
	static const int FIRST_TEST_FRAME_MS = 1000 * RICON_MediaPcmTestProfile.FRAME_SAMPLES / RICON_MediaPcmTestProfile.SAMPLE_RATE_HZ;
	static const int FIRST_TEST_FRAME_MAX_ROUND_TRIP_MS = 500;
	static const int TEST_WINDOW_MAX_FRAMES = 4;
	static const int GAME_TEST_CAPTURE_MAX_FRAMES = 64;
	static const int ROLLING_TEST_FRAMES = 500;
	static const int EXTENDED_ROLLING_TEST_FRAMES = 1000;
	protected static const int MAX_CAPTURE_MAP_SAMPLES = 48000;
	static const int MAX_ROLLING_TEST_FRAMES = MAX_CAPTURE_MAP_SAMPLES / RICON_MediaPcmTestProfile.FRAME_SAMPLES;
	static const int PREPARED_ROLLING_TEST_FRAMES = MAX_ROLLING_TEST_FRAMES + ROLLING_TEST_FRAMES;
	static const int ROLLING_TEST_GUARD_MARGIN_MS = 8;

	//! The test producer starts after the offer and confirms only after the contiguous window has elapsed.
	static RICON_MediaCaptureAnchor FirstTestFrame(RICON_MediaStreamBinding source, int offeredMs, int receivedMs, int localStartMs,
		int frameCount = 1, int revision = 1, int firstSampleIndex = 0, int maxFrames = TEST_WINDOW_MAX_FRAMES)
	{
		if (frameCount < 1 || frameCount > maxFrames || maxFrames > GAME_TEST_CAPTURE_MAX_FRAMES || revision <= 0 || firstSampleIndex < 0
			|| firstSampleIndex % RICON_MediaPcmTestProfile.FRAME_SAMPLES != 0) return null;
		int durationMs = frameCount * FIRST_TEST_FRAME_MS;
		return TestClockAnchor(source, offeredMs, receivedMs, localStartMs, durationMs, durationMs, revision, firstSampleIndex, 0);
	}

	//! A synthetic source can correlate its clock before it has collected a frame.
	static RICON_MediaCaptureAnchor FirstRollingTestClock(RICON_MediaStreamBinding source, int offeredMs, int receivedMs, int localStartMs,
		int revision = 1, int firstSampleIndex = 0)
	{
		if (revision <= 0 || !FitsRollingTestWindow(firstSampleIndex)) return null;
		int durationMs = ROLLING_TEST_FRAMES * FIRST_TEST_FRAME_MS;
		return TestClockAnchor(source, offeredMs, receivedMs, localStartMs, durationMs, 0, revision, firstSampleIndex, 3);
	}

	static bool IsRollingTestWindow(int frameCount)
	{
		return frameCount >= ROLLING_TEST_FRAMES && frameCount <= PREPARED_ROLLING_TEST_FRAMES && frameCount % ROLLING_TEST_FRAMES == 0;
	}

	static bool CanExtendRollingTestWindow(int frameCount)
	{
		return IsRollingTestWindow(frameCount) && frameCount <= MAX_ROLLING_TEST_FRAMES;
	}

	protected static bool FitsRollingTestWindow(int firstSampleIndex, int frameCount = ROLLING_TEST_FRAMES)
	{
		int samples = RICON_MediaPcmTestProfile.FRAME_SAMPLES;
		return IsRollingTestWindow(frameCount) && frameCount <= MAX_ROLLING_TEST_FRAMES
			&& firstSampleIndex >= 0 && firstSampleIndex % samples == 0
			&& firstSampleIndex <= int.MAX - frameCount * samples;
	}

	//! Retain the measured correlation and its error model. Only the local validity interval grows.
	static RICON_MediaCaptureAnchor ExtendRollingTestClock(RICON_MediaCaptureAnchor anchor, RICON_MediaStreamBinding source, int priorFrames)
	{
		if (!CanExtendRollingTestWindow(priorFrames) || !ValidAnchor(anchor, source)) return null;
		int nextFrames = priorFrames + ROLLING_TEST_FRAMES;
		if (!FitsRollingTestWindow(anchor.m_iFirstSampleIndex, nextFrames)) return null;
		int start = anchor.m_iCaptureAnchorLocalMs;
		int priorDuration = priorFrames * FIRST_TEST_FRAME_MS;
		int duration = nextFrames * FIRST_TEST_FRAME_MS;
		int captureError = anchor.m_iMaxCaptureErrorUs;
		if (captureError > int.MAX - duration) return null;
		// The 1000 ppm drift bound grows with the original correlation age.
		int priorEndPadding = (captureError + priorDuration) / 1000 + 1;
		int priorLength = anchor.m_iValidUntilLocalMs - start;
		bool initialWindow = priorFrames == ROLLING_TEST_FRAMES && captureError == 0 && priorLength == priorDuration + 4;
		int padding = (captureError + duration) / 1000 + 1;
		if (start < padding || start >= int.MAX - duration - padding
			|| (!initialWindow && priorLength != priorDuration + priorEndPadding)) return null;
		ref RICON_MediaCaptureAnchor extended = anchor.CloneAnchor();
		extended.m_iValidFromLocalMs = start - padding;
		extended.m_iValidUntilLocalMs = start + duration + padding;
		return extended;
	}

	static RICON_MediaCaptureEnvelope LastRollingTestFrame(RICON_MediaCaptureAnchor anchor, RICON_MediaStreamBinding source,
		int frameCount = ROLLING_TEST_FRAMES)
	{
		if (!anchor || !FitsRollingTestWindow(anchor.m_iFirstSampleIndex, frameCount)) return null;
		int samples = RICON_MediaPcmTestProfile.FRAME_SAMPLES;
		return Map(anchor, source, anchor.m_iFirstSampleIndex + (frameCount - 1) * samples, samples);
	}

	//! The successor uses the same measured correlation and carries all drift to the next sample boundary.
	static RICON_MediaCaptureAnchor PrepareRollingTestSuccessor(RICON_MediaCaptureAnchor prior, RICON_MediaStreamBinding source)
	{
		if (!ValidAnchor(prior, source) || prior.m_sTimebaseId != "game-open-rf" || prior.m_iMaxDriftPpm != 1000
			|| prior.m_iCaptureAnchorLocalMs != prior.m_iClockAnchorLocalMs || prior.m_iCaptureAnchorSubUs != 0
			|| !LastRollingTestFrame(prior, source, MAX_ROLLING_TEST_FRAMES)) return null;
		int duration = MAX_ROLLING_TEST_FRAMES * FIRST_TEST_FRAME_MS;
		int successorDuration = ROLLING_TEST_FRAMES * FIRST_TEST_FRAME_MS;
		int captureError = prior.m_iMaxCaptureErrorUs;
		if (captureError > int.MAX - duration - successorDuration || prior.m_iClockAnchorServerMs > int.MAX - duration) return null;
		// At 1000 ppm, elapsed milliseconds equal the additional uncertainty in microseconds.
		captureError += duration;
		int padding = (captureError + successorDuration) / 1000 + 1;
		int start = prior.m_iCaptureAnchorLocalMs + duration;
		int firstSample = prior.m_iFirstSampleIndex + MAX_CAPTURE_MAP_SAMPLES;
		if (!FitsRollingTestWindow(firstSample) || start < padding || start >= int.MAX - successorDuration - padding) return null;
		ref RICON_MediaCaptureAnchor next = prior.CloneAnchor();
		next.m_iFirstSampleIndex = firstSample;
		next.m_iCaptureAnchorLocalMs = start;
		next.m_iClockAnchorLocalMs = start;
		next.m_iClockAnchorServerMs = prior.m_iClockAnchorServerMs + duration;
		next.m_iMaxCaptureErrorUs = captureError;
		next.m_iValidFromLocalMs = start - padding;
		next.m_iValidUntilLocalMs = start + successorDuration + padding;
		return next;
	}

	//! Translate a fresh round-trip witness to the already agreed next sample boundary.
	static RICON_MediaCaptureAnchor MeasureRollingTestSuccessor(RICON_MediaCaptureAnchor prior, RICON_MediaStreamBinding source,
		int offeredMs, int receivedMs, int localWitnessMs)
	{
		if (offeredMs < 0 || receivedMs < offeredMs || localWitnessMs < 0) return null;
		int roundTrip = receivedMs - offeredMs;
		if (roundTrip > FIRST_TEST_FRAME_MAX_ROUND_TRIP_MS) return null;
		ref RICON_MediaCaptureAnchor next = PrepareRollingTestSuccessor(prior, source);
		if (!next) return null;
		int leadMs = next.m_iCaptureAnchorLocalMs - localWitnessMs;
		int durationMs = ROLLING_TEST_FRAMES * FIRST_TEST_FRAME_MS;
		if (leadMs < 0 || leadMs > durationMs || offeredMs + roundTrip / 2 > int.MAX - leadMs) return null;
		int firstSample = next.m_iFirstSampleIndex;
		int samples = RICON_MediaPcmTestProfile.FRAME_SAMPLES;
		ref RICON_MediaCaptureEnvelope expected = Map(next, source, firstSample, samples);
		if (!expected) return null;
		// At 1000 ppm, the time from the witness to capture adds leadMs microseconds of drift.
		next.m_iClockAnchorServerMs = offeredMs + roundTrip / 2 + leadMs;
		next.m_iMaxCaptureErrorUs = leadMs;
		next.m_iMaxMappingErrorUs = (roundTrip - roundTrip / 2 + 1) * 1000;
		int padding = (leadMs + durationMs) / 1000 + 1;
		next.m_iValidFromLocalMs = next.m_iCaptureAnchorLocalMs - padding;
		next.m_iValidUntilLocalMs = next.m_iCaptureAnchorLocalMs + durationMs + padding;
		ref RICON_MediaCaptureEnvelope measured = Map(next, source, firstSample, samples);
		if (!measured || measured.m_iLowerMs > expected.m_iUpperMs || expected.m_iLowerMs > measured.m_iUpperMs
			|| (measured.m_iLowerMs == expected.m_iUpperMs && measured.m_iLowerSubUs > expected.m_iUpperSubUs)
			|| (expected.m_iLowerMs == measured.m_iUpperMs && expected.m_iLowerSubUs > measured.m_iUpperSubUs)) return null;
		return next;
	}

	//! Find the first prospective frame whose entire capture follows a listener grant.
	static int FirstRollingSampleAfter(RICON_MediaCaptureAnchor anchor, RICON_MediaStreamBinding source, int grantMs,
		int frameCount = ROLLING_TEST_FRAMES)
	{
		if (grantMs < 0 || !ValidAnchor(anchor, source) || !FitsRollingTestWindow(anchor.m_iFirstSampleIndex, frameCount)) return -1;
		int frameSamples = RICON_MediaPcmTestProfile.FRAME_SAMPLES;
		int low, high = frameCount;
		while (low < high)
		{
			int middle = (low + high) / 2;
			ref RICON_MediaCaptureEnvelope frame = Map(anchor, source, anchor.m_iFirstSampleIndex + middle * frameSamples, frameSamples);
			if (!frame) return -1;
			if (frame.m_iLowerMs > grantMs) high = middle;
			else low = middle + 1;
		}
		if (low < frameCount) return anchor.m_iFirstSampleIndex + low * frameSamples;
		return -1;
	}

	protected static RICON_MediaCaptureAnchor TestClockAnchor(RICON_MediaStreamBinding source, int offeredMs, int receivedMs,
		int localStartMs, int durationMs, int elapsedMs, int revision, int firstSampleIndex, int driftPaddingMs)
	{
		if (!source || !source.IsValid() || source.m_sProfileId != RICON_MediaPcmTestProfile.PROFILE_ID
			|| offeredMs < 0 || receivedMs < offeredMs || receivedMs >= int.MAX - 1
			|| localStartMs < driftPaddingMs || localStartMs >= int.MAX - durationMs - driftPaddingMs - 1) return null;
		int intervalMs = receivedMs - offeredMs;
		if (intervalMs < elapsedMs || intervalMs > FIRST_TEST_FRAME_MAX_ROUND_TRIP_MS) return null;
		int startRangeMs = intervalMs - elapsedMs;
		ref RICON_MediaCaptureAnchor anchor = new RICON_MediaCaptureAnchor();
		anchor.m_Binding = source.CloneBinding();
		anchor.m_sTimebaseId = "game-open-rf";
		anchor.m_iMappingRevision = revision;
		anchor.m_iFirstSampleIndex = firstSampleIndex;
		anchor.m_iSampleRateHz = RICON_MediaPcmTestProfile.SAMPLE_RATE_HZ;
		anchor.m_iCaptureAnchorLocalMs = localStartMs;
		anchor.m_iClockAnchorLocalMs = localStartMs;
		anchor.m_iClockAnchorServerMs = offeredMs + startRangeMs / 2;
		anchor.m_iValidFromLocalMs = localStartMs - driftPaddingMs;
		// Map requires the frame end to lie strictly inside the local interval.
		anchor.m_iValidUntilLocalMs = localStartMs + durationMs + driftPaddingMs + 1;
		anchor.m_iMaxMappingErrorUs = 1000 * (startRangeMs - startRangeMs / 2 + 1);
		if (driftPaddingMs > 0) anchor.m_iMaxDriftPpm = 1000;
		return anchor;
	}

	static bool ValidAnchor(RICON_MediaCaptureAnchor anchor, RICON_MediaStreamBinding source)
	{
		if (!anchor || !anchor.m_Binding || !source || !source.IsValid() || !anchor.m_Binding.Same(source)) return false;
		if (!RICON_TemporalSnapshots.ValidKey(anchor.m_sTimebaseId) || anchor.m_iMappingRevision <= 0) return false;
		if (anchor.m_iFirstSampleIndex < 0 || anchor.m_iFirstSampleIndex >= int.MAX) return false;
		if (anchor.m_iSampleRateHz < 8000 || anchor.m_iSampleRateHz > 192000) return false;
		if (anchor.m_iMaxDriftPpm < 0 || anchor.m_iMaxDriftPpm > 1000) return false;
		if (anchor.m_iMaxCaptureErrorUs < 0 || anchor.m_iMaxMappingErrorUs < 0) return false;
		if (anchor.m_iMaxCaptureErrorUs > int.MAX - anchor.m_iMaxMappingErrorUs) return false;
		int captureMs = anchor.m_iCaptureAnchorLocalMs;
		int captureSubUs = anchor.m_iCaptureAnchorSubUs;
		return LocalCovered(anchor, captureMs, captureSubUs, captureMs, captureSubUs, anchor.m_iMaxCaptureErrorUs);
	}

	//! Match the exact envelope and the conservative whole-millisecond bounds derived from that envelope.
	static bool MatchesMappedBounds(RICON_MediaCaptureAnchor anchor, RICON_MediaCaptureEnvelope envelope,
		int lowerMs, int upperMs)
	{
		if (!envelope || !envelope.m_Binding || lowerMs < 0 || upperMs <= lowerMs || lowerMs != envelope.m_iLowerMs) return false;
		ref RICON_MediaCaptureEnvelope expected = Map(anchor, envelope.m_Binding, envelope.m_iFirstSampleIndex, envelope.m_iSampleCount);
		if (!expected || !expected.SameEnvelope(envelope)) return false;
		int ceiling = expected.m_iUpperMs;
		if (expected.m_iUpperSubUs > 0)
		{
			if (ceiling == int.MAX) return false;
			ceiling++;
		}
		return upperMs == ceiling;
	}

	//! The anchor comes from trusted capture qualification. This arithmetic cannot establish its provenance.
	static RICON_MediaCaptureEnvelope Map(RICON_MediaCaptureAnchor anchor, RICON_MediaStreamBinding source,
		int firstSample, int sampleCount)
	{
		if (!ValidAnchor(anchor, source) || firstSample < anchor.m_iFirstSampleIndex) return null;
		if (sampleCount <= 0 || sampleCount > MAX_CAPTURE_MAP_SAMPLES || firstSample > int.MAX - sampleCount) return null;

		int firstElapsedMs, firstElapsedUs, endElapsedMs, endElapsedUs;
		int firstOffset = firstSample - anchor.m_iFirstSampleIndex;
		int endOffset = firstOffset + sampleCount;
		Elapsed(firstOffset, anchor.m_iSampleRateHz, false, firstElapsedMs, firstElapsedUs);
		Elapsed(endOffset, anchor.m_iSampleRateHz, true, endElapsedMs, endElapsedUs);
		int driftUs = DriftBoundUs(endElapsedMs, endElapsedUs, anchor.m_iMaxDriftPpm);
		if (driftUs > int.MAX - anchor.m_iMaxCaptureErrorUs - anchor.m_iMaxMappingErrorUs) return null;
		int captureErrorUs = anchor.m_iMaxCaptureErrorUs + driftUs;

		int firstMs, firstUs, endMs, endUs;
		if (!LocalPoint(anchor, firstElapsedMs, firstElapsedUs, firstMs, firstUs)) return null;
		if (!LocalPoint(anchor, endElapsedMs, endElapsedUs, endMs, endUs)) return null;
		if (!LocalCovered(anchor, firstMs, firstUs, endMs, endUs, captureErrorUs)) return null;

		int estimateMs, estimateUs, lowerMs, lowerUs, upperMs, upperUs, unusedMs, unusedUs;
		int mappingErrorUs = captureErrorUs + anchor.m_iMaxMappingErrorUs;
		if (RICON_TemporalClock.MapInterval(firstMs, firstUs, anchor.m_iClockAnchorLocalMs, anchor.m_iClockAnchorServerMs,
			anchor.m_iValidFromLocalMs, anchor.m_iValidUntilLocalMs, mappingErrorUs,
			estimateMs, estimateUs, lowerMs, lowerUs, unusedMs, unusedUs) != 0) return null;
		if (RICON_TemporalClock.MapInterval(endMs, endUs, anchor.m_iClockAnchorLocalMs, anchor.m_iClockAnchorServerMs,
			anchor.m_iValidFromLocalMs, anchor.m_iValidUntilLocalMs, mappingErrorUs,
			estimateMs, estimateUs, unusedMs, unusedUs, upperMs, upperUs) != 0) return null;

		RICON_MediaCaptureEnvelope envelope = new RICON_MediaCaptureEnvelope();
		envelope.m_Binding = source.CloneBinding();
		envelope.m_sTimebaseId = anchor.m_sTimebaseId;
		envelope.m_iMappingRevision = anchor.m_iMappingRevision;
		envelope.m_iFirstSampleIndex = firstSample;
		envelope.m_iSampleCount = sampleCount;
		envelope.m_iLowerMs = lowerMs;
		envelope.m_iLowerSubUs = lowerUs;
		envelope.m_iUpperMs = upperMs;
		envelope.m_iUpperSubUs = upperUs;
		return envelope;
	}

	protected static void Elapsed(int offset, int rate, bool roundUp, out int ms, out int subUs)
	{
		// Divide each remainder first so no product needs more than signed int32.
		int scaledMs = (offset % rate) * 1000;
		int scaledUs = (scaledMs % rate) * 1000;
		ms = (offset / rate) * 1000 + scaledMs / rate;
		subUs = scaledUs / rate;
		if (roundUp && scaledUs % rate != 0) subUs++;
		if (subUs == 1000)
		{
			ms++;
			subUs = 0;
		}
	}

	//! Ppm bounds the time error as a fraction of nominal elapsed time.
	protected static int DriftBoundUs(int elapsedMs, int elapsedSubUs, int ppm)
	{
		int remainderUs = (elapsedMs % 1000) * 1000 + elapsedSubUs;
		int scaledRemainder = remainderUs * ppm;
		int driftUs = (elapsedMs / 1000) * ppm + scaledRemainder / 1000000;
		if (scaledRemainder % 1000000 != 0) driftUs++;
		return driftUs;
	}

	protected static bool LocalPoint(RICON_MediaCaptureAnchor anchor, int elapsedMs, int elapsedUs,
		out int pointMs, out int pointUs)
	{
		int sumUs = anchor.m_iCaptureAnchorSubUs + elapsedUs;
		int offsetMs = elapsedMs + sumUs / 1000;
		if (anchor.m_iCaptureAnchorLocalMs > int.MAX - offsetMs) return false;
		pointMs = anchor.m_iCaptureAnchorLocalMs + offsetMs;
		pointUs = sumUs % 1000;
		return true;
	}

	protected static bool LocalCovered(RICON_MediaCaptureAnchor anchor, int firstMs, int firstUs,
		int endMs, int endUs, int captureErrorUs)
	{
		if (anchor.m_iValidFromLocalMs < 0 || anchor.m_iValidUntilLocalMs <= anchor.m_iValidFromLocalMs) return false;
		if (anchor.m_iClockAnchorLocalMs < anchor.m_iValidFromLocalMs || anchor.m_iClockAnchorLocalMs >= anchor.m_iValidUntilLocalMs
			|| anchor.m_iClockAnchorServerMs < 0) return false;
		if (!RICON_TemporalClock.ContainsInterval(firstMs, firstUs, endMs, endUs,
			anchor.m_iValidFromLocalMs, anchor.m_iValidUntilLocalMs)) return false;
		int errorMs = captureErrorUs / 1000;
		int errorUs = captureErrorUs % 1000;
		int leftMs = firstMs - anchor.m_iValidFromLocalMs;
		int rightMs = anchor.m_iValidUntilLocalMs - endMs;
		if (leftMs < errorMs || (leftMs == errorMs && firstUs < errorUs)) return false;
		return rightMs > errorMs && (rightMs - errorMs > 1 || endUs + errorUs < 1000);
	}
}
