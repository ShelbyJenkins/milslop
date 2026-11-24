// Shared lifecycle for the native runtime cases, installed only in validation copies.
class TW_ServerValidationComponentClass : ScriptComponentClass {}

class TW_ServerValidationComponent : ScriptComponent
{
	static bool Combined;
	static ref array<TW_ServerValidationComponent> Cases = {};
	protected bool m_Failed;
	protected bool m_Finished;
	protected bool m_Started;

	override protected void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (!Replication.IsServer()) return;
		Cases.Insert(this);
		GetGame().GetCallqueue().CallLater(StartStandalone, 1000, false);
	}

	protected void StartStandalone()
	{
		if (!Combined) StartValidation();
	}

	void StartValidation()
	{
		if (m_Started || !Replication.IsServer()) return;
		m_Started = true;
		Print(GetLabel() + " event=started");
		Begin();
	}

	bool IsFinished() { return m_Finished; }
	bool HasFailed() { return m_Failed; }
	string GetLabel() { return "TW_RUNTIME"; }
	protected void Begin() {}
	protected void RemoveCallbacks() {}
	protected void Cleanup() {}

	protected void Check(bool condition, string label)
	{
		if (condition) Print(GetLabel() + " pass " + label);
		else
		{
			m_Failed = true;
			Print(GetLabel() + " FAIL " + label, LogLevel.ERROR);
		}
	}

	protected void Finish()
	{
		if (m_Finished) return;
		m_Finished = true;
		RemoveCallbacks();
		Cleanup();
		if (m_Failed) Print(GetLabel() + " result=fail", LogLevel.ERROR);
		else Print(GetLabel() + " result=pass");
		if (!Combined) GetGame().RequestClose();
	}

	override void OnDelete(IEntity owner)
	{
		if (GetGame())
		{
			GetGame().GetCallqueue().Remove(StartStandalone);
			RemoveCallbacks();
		}
		Cases.RemoveItem(this);
		super.OnDelete(owner);
	}
}
