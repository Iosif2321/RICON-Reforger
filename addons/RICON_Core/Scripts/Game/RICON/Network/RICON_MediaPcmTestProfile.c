//! Deterministic mono PCM16-LE payload for V1 transport and decode fixtures.
class RICON_MediaPcmTestProfile
{
	static const string PROFILE_ID = "TEST_ONLY_PCM_S16LE_8K_V1";
	static const int SAMPLE_RATE_HZ = 8000;
	static const int FRAME_SAMPLES = 32;
	static const int FRAME_DURATION_MS = 4;
	static const int PAYLOAD_BYTES = 64;
	static const int PACKED_WORDS = PAYLOAD_BYTES / 4;

	static array<int> BuildOutputTestTone(int hz)
	{
		if (hz != 600 && hz != 1200) return null;
		array<int> samples = {};
		for (int i = 0; i < FRAME_SAMPLES; i++)
			samples.Insert(Math.Round(3000 * Math.Sin(6.2831853 * i * hz / SAMPLE_RATE_HZ)));
		return samples;
	}

	static int MatchOutputTestTone(array<int> pcm)
	{
		if (!pcm || pcm.Count() != PAYLOAD_BYTES) return 0;
		for (int hz = 600; hz <= 1200; hz += 600)
		{
			array<int> candidate = Encode(BuildOutputTestTone(hz));
			bool matches = true;
			for (int i = 0; i < PAYLOAD_BYTES; i++)
			{
				if (pcm[i] == candidate[i]) continue;
				matches = false;
				break;
			}
			if (matches) return hz;
		}
		return 0;
	}

	static array<int> Encode(array<int> samples, int frames = 1)
	{
		if (frames < 1 || frames > RICON_MediaCaptureClock.TEST_WINDOW_MAX_FRAMES
			|| !samples || samples.Count() != frames * FRAME_SAMPLES) return null;
		array<int> bytes = {};
		bytes.Reserve(frames * PAYLOAD_BYTES);
		foreach (int sample : samples)
		{
			if (sample < -32768 || sample > 32767) return null;
			bytes.Insert(sample & 255);
			bytes.Insert((sample >> 8) & 255);
		}
		return bytes;
	}

	//! The caller has already validated the byte range and its offset.
	static int PackWord(array<int> bytes, int offset)
	{
		return bytes[offset] | (bytes[offset + 1] << 8) | (bytes[offset + 2] << 16) | (bytes[offset + 3] << 24);
	}

	static void AppendWordBytes(int word, array<int> bytes)
	{
		for (int shift = 0; shift < 32; shift += 8) bytes.Insert((word >> shift) & 255);
	}

	static array<int> PackWindow(array<int> bytes)
	{
		if (!bytes || bytes.Count() < 2 * PAYLOAD_BYTES || bytes.Count() % PAYLOAD_BYTES != 0
			|| bytes.Count() > RICON_MediaCaptureClock.TEST_WINDOW_MAX_FRAMES * PAYLOAD_BYTES) return null;
		foreach (int octet : bytes)
			if (octet < 0 || octet > 255) return null;
		array<int> packed = {};
		packed.Reserve(bytes.Count() / 4);
		for (int offset = 0; offset < bytes.Count(); offset += 4) packed.Insert(PackWord(bytes, offset));
		return packed;
	}

	static int PackedFrameCount(array<int> packed)
	{
		if (!packed || packed.Count() < 2 * PACKED_WORDS || packed.Count() % PACKED_WORDS != 0
			|| packed.Count() > RICON_MediaCaptureClock.TEST_WINDOW_MAX_FRAMES * PACKED_WORDS) return 0;
		return packed.Count() / PACKED_WORDS;
	}

	static array<int> ReadPackedFrame(array<int> packed, int frame)
	{
		if (frame < 0 || frame >= PackedFrameCount(packed)) return null;
		array<int> bytes = {};
		bytes.Reserve(PAYLOAD_BYTES);
		int firstWord = frame * PACKED_WORDS;
		for (int word = firstWord; word < firstWord + PACKED_WORDS; word++) AppendWordBytes(packed[word], bytes);
		return bytes;
	}

	//! The caller must acquire the decision from its exact authorized RX route.
	static array<int> Decode(RICON_MediaStreamBinding source, RICON_MediaPlayoutDecision decision)
	{
		if (!source || !source.IsValid() || source.m_sProfileId != PROFILE_ID) return null;
		if (!decision || decision.m_sKind != "PLAY" || decision.m_iSlotCount != 1 || decision.m_iSampleCount != FRAME_SAMPLES) return null;
		if (decision.m_iSequence < 0 || decision.m_iSequence >= int.MAX || decision.m_iFirstSampleIndex < 0
			|| decision.m_iFirstSampleIndex > int.MAX - FRAME_SAMPLES) return null;

		RICON_QueuedMediaBlock block = decision.m_Block;
		if (!block || !source.Same(block.m_Binding) || block.m_iSequence != decision.m_iSequence
			|| block.m_iFirstSampleIndex != decision.m_iFirstSampleIndex || block.m_iSampleCount != FRAME_SAMPLES) return null;
		return DecodeBytes(block.m_Bytes);
	}

	static array<int> DecodeBytes(array<int> bytes)
	{
		if (!bytes || bytes.Count() != PAYLOAD_BYTES) return null;
		array<int> samples = {};
		samples.Reserve(FRAME_SAMPLES);
		for (int index = 0; index < PAYLOAD_BYTES; index += 2)
		{
			int low = bytes[index];
			int high = bytes[index + 1];
			if (low < 0 || low > 255 || high < 0 || high > 255) return null;
			int sample = low | (high << 8);
			if (sample >= 32768) sample -= 65536;
			samples.Insert(sample);
		}
		return samples;
	}
}
