[ComponentEditorProps(category: "GameScripted/Mil Slop")]
class MS_PersonalRadioItemComponentClass : ScriptComponentClass {}

class MS_PersonalRadioItemComponent : ScriptComponent
{
	protected BaseRadioComponent m_Radio;
	protected BaseTransceiver m_Home;
	protected int m_iHomeFrequency;
	protected MS_PersonalRadioAssignments m_Assignments;
	protected string m_sIdentity;

	void Assign(MS_PersonalRadioAssignments assignments, string identity, int frequency)
	{
		if (frequency == m_iHomeFrequency && identity == m_sIdentity)
			return;
		m_Assignments = assignments;
		m_sIdentity = identity;
		m_iHomeFrequency = frequency;
		if (!m_Radio)
		{
			m_Radio = BaseRadioComponent.Cast(GetOwner().FindComponent(BaseRadioComponent));
			m_Home = m_Radio.GetTransceiver(0);
			m_Radio.m_OnTansceiverFrequencyChangedInvoker.Insert(OnFrequencyChanged);
			array<BaseUserAction> actions = {};
			ActionsManagerComponent.Cast(GetOwner().FindComponent(ActionsManagerComponent)).GetActionsList(actions);
			foreach (BaseUserAction action : actions)
			{
				if (SCR_RadioTuningUserAction.Cast(action))
					action.SetActionEnabled_S(false);
			}
			m_Radio.SetPower(true);
		}

		RestoreHome();
		BaseTransceiver dial = m_Radio.GetTransceiver(1);
		int saved = assignments.GetDial(identity, frequency);
		if (dial.GetFrequency() != saved)
			dial.SetFrequency(saved);
	}

	protected void OnFrequencyChanged(BaseTransceiver transceiver, int oldFrequency, int frequency)
	{
		if (transceiver != m_Home)
		{
			m_Assignments.RememberDial(m_sIdentity, frequency);
			return;
		}
		if (frequency == m_iHomeFrequency)
			return;
		// Native group membership can retune the first transceiver directly.
		GetGame().GetCallqueue().Remove(RestoreHome);
		GetGame().GetCallqueue().CallLater(RestoreHome);
	}

	protected void RestoreHome()
	{
		if (m_Home.GetFrequency() != m_iHomeFrequency)
			m_Home.SetFrequency(m_iHomeFrequency);
	}

	override void OnDelete(IEntity owner)
	{
		if (m_Radio)
		{
			m_Radio.m_OnTansceiverFrequencyChangedInvoker.Remove(OnFrequencyChanged);
			GetGame().GetCallqueue().Remove(RestoreHome);
		}
		super.OnDelete(owner);
	}
}

modded class SCR_VONEntryRadio
{
	protected bool m_bMS_Personal;

	bool MS_IsPersonalRadio() { return m_bMS_Personal; }

	override void SetRadioEntry(notnull BaseTransceiver transceiver, int number, SCR_GadgetComponent gadgetComp)
	{
		super.SetRadioEntry(transceiver, number, gadgetComp);
		m_bMS_Personal = transceiver.GetRadio().GetOwner().FindComponent(MS_PersonalRadioItemComponent) != null;
	}

	override void AdjustEntry(int modifier)
	{
		if (m_bMS_Personal)
			AdjustEntryModif(modifier);
		else
			super.AdjustEntry(modifier);
	}

	override void AdjustEntryModif(int modifier)
	{
		if (m_bMS_Personal && m_RadioTransceiver)
		{
			SetUsable(m_RadioTransceiver.GetRadio().IsPowered());
			if (modifier == 0 || m_iTransceiverNumber == 1)
			{
				m_iFrequency = m_RadioTransceiver.GetFrequency();
				float mhz = m_iFrequency / 1000.0;
				m_sText = mhz.ToString(3, 1) + " " + LABEL_FREQUENCY_UNITS;
				return;
			}
		}
		super.AdjustEntryModif(modifier);
	}

	override void SetChannelText(string channel)
	{
		if (m_bMS_Personal)
		{
			channel = "Dial";
			if (m_iTransceiverNumber == 1)
				channel = "Your frequency";
		}
		super.SetChannelText(channel);
	}

	override void Update()
	{
		if (m_bMS_Personal && m_RadioTransceiver && m_iFrequency != m_RadioTransceiver.GetFrequency())
			AdjustEntryModif(0);
		super.Update();
	}
}

modded class SCR_VONController
{
	protected static const string MS_DIAL_SELECTED = "MS_PersonalRadioDialSelected";
	protected BaseRadioComponent m_MS_TransmittingPersonalRadio;

	override void AddEntry(SCR_VONEntry entry)
	{
		super.AddEntry(entry);
		SCR_VONEntryRadio radio = SCR_VONEntryRadio.Cast(entry);
		if (radio && radio.MS_IsPersonalRadio() && radio.GetTransceiverNumber() == 2 && GameSessionStorage.s_Data.Contains(MS_DIAL_SELECTED))
			SetEntryActive(entry);
	}

	override void SetEntryActive(SCR_VONEntry entry, bool setFromMenu = false)
	{
		// The engine selects CH1 while it is still registering the new radio.
		if (setFromMenu || (m_ActiveEntry && entry != m_ActiveEntry))
		{
			SCR_VONEntryRadio radio = SCR_VONEntryRadio.Cast(entry);
			if (radio && radio.MS_IsPersonalRadio())
			{
				if (radio.GetTransceiverNumber() == 2)
					GameSessionStorage.s_Data.Set(MS_DIAL_SELECTED, "1");
				else
					GameSessionStorage.s_Data.Remove(MS_DIAL_SELECTED);
			}
		}
		super.SetEntryActive(entry, setFromMenu);
	}

	override protected bool ActivateVON(notnull SCR_VONEntry entry, EVONTransmitType transmitType = EVONTransmitType.NONE)
	{
		SCR_VONEntryRadio radio = SCR_VONEntryRadio.Cast(entry);
		if (!radio || !radio.MS_IsPersonalRadio())
			return super.ActivateVON(entry, transmitType);

		// Stock VON checks the player's faction key even on a neutral warm-up body.
		string factionKey = m_sLocalEncryptionKey;
		m_MS_TransmittingPersonalRadio = radio.GetTransceiver().GetRadio();
		bool active = super.ActivateVON(entry, transmitType);
		m_MS_TransmittingPersonalRadio = null;
		m_sLocalEncryptionKey = factionKey;
		return active;
	}

	override protected void InitEncryptionKey()
	{
		if (m_MS_TransmittingPersonalRadio)
			m_sLocalEncryptionKey = m_MS_TransmittingPersonalRadio.GetEncryptionKey();
		else
			super.InitEncryptionKey();
	}
}

[BaseContainerProps()]
modded class SCR_VONRadialDisplay
{
	override void UpdateFrequencyList(notnull SCR_VONEntryRadio entry)
	{
		if (entry.MS_IsPersonalRadio())
			SetFrequenciesVisible(false);
		else
			super.UpdateFrequencyList(entry);
	}
}
