[ComponentEditorProps(category: "GameScripted/MotorPool", description: "Keeps an uncrewed ground or water pad stocked. Replaces its vehicle after continuous pad vacancy, destruction or abandonment after use.")]
class MP_RespawningVehicleComponentClass : ScriptComponentClass
{
}

class MP_RespawningVehicleComponent : ScriptComponent
{
	[Attribute("30", UIWidgets.EditBox, "Seconds the whole vehicle slot must remain clear before another vehicle is requested. Returning vehicles and other blockers restart the timer. The first vehicle is requested at startup.", "0 604800 1", category: "MotorPool/Respawn")]
	protected float m_fEmptySeconds;

	[Attribute("30", UIWidgets.EditBox, "Seconds a wreck must remain without living occupants before it is removed. Also clears unrelated wrecks obstructing this pad. Empty Seconds starts after the slot clears.", "0 604800 1", category: "MotorPool/Respawn")]
	protected float m_fWreckSeconds;

	[Attribute("60", UIWidgets.EditBox, "Seconds without living occupants after the vehicle has been boarded or left its pad before removal. Restocking then waits Empty Seconds. The timer starts only after use. Living occupants, including AI and unconscious characters, prevent removal.", "0 604800 1", category: "MotorPool/Respawn")]
	protected float m_fAbandonedSeconds;

	[Attribute("", UIWidgets.ResourceNamePicker, "Optional random vehicle list. Every spawn, including the first, chooses one entry with equal probability; repeats are allowed. Leave empty to use the pad's Vehicle Prefab. Every entry must fit the pad's slot and surface.", "et", category: "MotorPool/Respawn")]
	protected ref array<ResourceName> m_aVehiclePrefabs;

	protected float m_fEmptySinceMs = -1;
	protected bool m_bRequireEmptyDelay;

	bool HasValidTimers()
	{
		return m_fEmptySeconds >= 0 && m_fEmptySeconds <= 604800
			&& m_fWreckSeconds >= 0 && m_fWreckSeconds <= 604800
			&& m_fAbandonedSeconds >= 0 && m_fAbandonedSeconds <= 604800;
	}

	float GetWreckSeconds() { return m_fWreckSeconds; }

	void GetVehiclePrefabs(ResourceName fallback, notnull array<ResourceName> prefabs)
	{
		if (m_aVehiclePrefabs && !m_aVehiclePrefabs.IsEmpty())
			prefabs.Copy(m_aVehiclePrefabs);
		else
			prefabs.Insert(fallback);
	}

	void OnSpawned()
	{
		OnCleared();
	}

	void OnCleared()
	{
		m_fEmptySinceMs = -1;
		m_bRequireEmptyDelay = true;
	}

	void OnRequested(string reason)
	{
		if (reason == "empty") m_bRequireEmptyDelay = true;
	}

	bool NeedsEmptyDelay(bool blocked)
	{
		bool delayElapsed = HasEmptyDelayElapsed(blocked);
		return m_bRequireEmptyDelay && !delayElapsed;
	}

	string GetReplacementReason(MP_VehicleActivity activity, bool blocked, bool wrecked)
	{
		if (!activity || !activity.m_Vehicle || activity.m_Vehicle.IsDeleted())
		{
			bool delayElapsed = HasEmptyDelayElapsed(blocked);
			if (blocked)
				return "";
			if (!m_bRequireEmptyDelay)
				return "missing";
			if (delayElapsed)
				return "empty";
			return "";
		}
		if (activity.CanRemoveWreck(m_fWreckSeconds))
			return "wrecked";
		if (!wrecked && activity.HasBeenUsed() && activity.IsAbandoned(m_fAbandonedSeconds))
			return "abandoned";

		if (HasEmptyDelayElapsed(blocked))
			return "empty";
		return "";
	}

	protected bool HasEmptyDelayElapsed(bool blocked)
	{
		if (blocked)
		{
			m_fEmptySinceMs = -1;
			return false;
		}
		float now = GetGame().GetWorld().GetWorldTime();
		if (m_fEmptySinceMs < 0)
			m_fEmptySinceMs = now;
		return now - m_fEmptySinceMs >= m_fEmptySeconds * 1000;
	}
}
