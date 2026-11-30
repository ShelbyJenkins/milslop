class MS_PersonalRadioAssignments
{
	protected static const string SESSION_KEY = "MS_PersonalRadioAssignments";
	protected ref map<string, int> m_Frequencies = new map<string, int>();
	protected ref map<string, int> m_Dials = new map<string, int>();
	protected ref map<string, int> m_DisconnectedAt = new map<string, int>();
	protected ref array<int> m_Free = {};

	void MS_PersonalRadioAssignments()
	{
		for (int frequency = 32000; frequency <= 68000; frequency += 100)
			m_Free.Insert(frequency);
	}

	void Restore()
	{
		string saved;
		if (!GameSessionStorage.s_Data.Find(SESSION_KEY, saved))
			return;

		JsonLoadContext state = new JsonLoadContext();
		if (!state.LoadFromString(saved))
			return;
		state.ReadValue("frequencies", m_Frequencies);
		if (!state.ReadValue("offlineSince", m_DisconnectedAt))
		{
			m_DisconnectedAt = new map<string, int>();
			map<string, int> ticks = new map<string, int>();
			if (state.ReadValue("disconnected", ticks))
			{
				int now = System.GetUnixTime();
				foreach (string identity, int tick : ticks)
					m_DisconnectedAt.Set(identity, now - System.GetTickCount(tick) / 1000);
			}
		}
		if (!state.ReadValue("dials", m_Dials))
			m_Dials = new map<string, int>();
		foreach (int frequency : m_Frequencies)
			m_Free.RemoveItem(frequency);
	}

	void Save()
	{
		JsonSaveContext state = new JsonSaveContext();
		state.WriteValue("frequencies", m_Frequencies);
		state.WriteValue("offlineSince", m_DisconnectedAt);
		state.WriteValue("dials", m_Dials);
		GameSessionStorage.s_Data.Set(SESSION_KEY, state.SaveToString());
	}

	void Connect(string identity, string previousIdentity)
	{
		if (!previousIdentity.IsEmpty() && previousIdentity != identity)
		{
			bool hasHome = m_Frequencies.Contains(identity);
			int dial;
			if (!hasHome && !m_Dials.Contains(identity) && m_Dials.Find(previousIdentity, dial))
				m_Dials.Set(identity, dial);
			m_Dials.Remove(previousIdentity);
			int previous;
			if (m_Frequencies.Find(previousIdentity, previous))
			{
				if (hasHome)
					m_Free.Insert(previous);
				else
					m_Frequencies.Set(identity, previous);
				m_Frequencies.Remove(previousIdentity);
				m_DisconnectedAt.Remove(previousIdentity);
			}
		}
		m_DisconnectedAt.Remove(identity);
	}

	void Disconnect(string identity, int now)
	{
		if (m_Frequencies.Contains(identity) && !m_DisconnectedAt.Contains(identity))
			m_DisconnectedAt.Set(identity, now);
	}

	int GetDial(string identity, int home)
	{
		int dial;
		if (m_Dials.Find(identity, dial))
			return dial;
		return home;
	}

	void RememberDial(string identity, int frequency)
	{
		int home;
		if (m_Frequencies.Find(identity, home) && GetDial(identity, home) != frequency)
			m_Dials.Set(identity, frequency);
	}

	int Assign(string identity)
	{
		int frequency;
		if (m_Frequencies.Find(identity, frequency))
			return frequency;

		if (!m_Free.IsEmpty())
		{
			int index = m_Free.GetRandomIndex();
			frequency = m_Free[index];
			m_Free.Remove(index);
		}
		else
		{
			string oldest;
			int leftAt = int.MAX;
			foreach (string key, int disconnected : m_DisconnectedAt)
			{
				if (disconnected < leftAt)
				{
					oldest = key;
					leftAt = disconnected;
				}
			}
			if (oldest.IsEmpty())
				return 0;
			frequency = m_Frequencies.Get(oldest);
			m_Frequencies.Remove(oldest);
			m_DisconnectedAt.Remove(oldest);
		}

		m_Frequencies.Set(identity, frequency);
		return frequency;
	}
}
