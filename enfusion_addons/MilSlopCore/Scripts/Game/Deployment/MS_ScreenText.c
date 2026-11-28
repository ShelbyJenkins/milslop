enum MS_EScreenTextEntrance
{
	NONE,
	FADE,
	POP
}

class MS_ScreenTextComponent : ScriptedWidgetComponent
{
	[Attribute("5", UIWidgets.EditBox, "Total seconds including delays, entrances and fade-out. Zero disables timed playback.", "0 120 0.1")]
	float m_fDurationSeconds;
	[Attribute("0", UIWidgets.EditBox, "Fade-out duration in seconds, within the total display duration.", "0 10 0.1")]
	float m_fFadeOutSeconds;
}

class MS_ScreenTextAnimationComponent : ScriptedWidgetComponent
{
	[Attribute("0", UIWidgets.EditBox, "Seconds from playback start before this widget enters.", "0 120 0.1")]
	float m_fDelaySeconds;
	[Attribute("0", UIWidgets.ComboBox, "Entrance animation for this widget. Pop requires a ScaleWidget.", "", ParamEnumArray.FromEnum(MS_EScreenTextEntrance))]
	MS_EScreenTextEntrance m_eEntrance;
	[Attribute("0", UIWidgets.EditBox, "Entrance duration in seconds.", "0 10 0.1")]
	float m_fEntranceSeconds;
	[Attribute("1", UIWidgets.EditBox, "Initial scale multiplier for Pop. One means no size change.", "0.1 4 0.1")]
	float m_fPopScale;

	protected Widget m_Widget;
	protected ScaleWidget m_Scale;
	protected float m_fOpacity;
	protected float m_fScale;

	bool Initialize(Widget widget)
	{
		m_Widget = widget;
		m_Scale = ScaleWidget.Cast(widget);
		m_fOpacity = widget.GetOpacity();
		if (m_Scale) m_fScale = m_Scale.GetScale();
		if (m_Scale && m_eEntrance == MS_EScreenTextEntrance.POP) m_Scale.SetScaleMode(EScaleWidgetMode.USER_DEFINED);
		return m_eEntrance != MS_EScreenTextEntrance.POP || m_Scale != null;
	}

	void Update(float elapsed)
	{
		float opacity = 1;
		float scale = 1;
		if (elapsed >= 0)
		{
			elapsed -= m_fDelaySeconds;
			if (elapsed < 0) opacity = 0;
			else
			{
				float progress = 1;
				if (m_fEntranceSeconds > 0) progress = Math.Clamp(elapsed / m_fEntranceSeconds, 0, 1);
				if (m_eEntrance == MS_EScreenTextEntrance.FADE) opacity = progress;
				if (m_eEntrance == MS_EScreenTextEntrance.POP)
				{
					float inverse = progress - 1;
					float eased = 1 + 2.70158 * inverse * inverse * inverse + 1.70158 * inverse * inverse;
					scale = Math.Lerp(m_fPopScale, 1, eased);
				}
			}
		}
		m_Widget.SetOpacity(m_fOpacity * opacity);
		if (m_Scale && m_eEntrance == MS_EScreenTextEntrance.POP)
			m_Scale.SetScale(m_fScale * scale);
	}
}

class MS_ScreenTextRow
{
	protected Widget m_Container;
	protected TextWidget m_Text;
	protected TextWidget m_Labels;
	protected string m_sAuthoredCaption;
	protected string m_sAuthoredLabels;

	void MS_ScreenTextRow(Widget container, TextWidget text, TextWidget labels)
	{
		m_Container = container;
		m_Text = text;
		m_Labels = labels;
		m_sAuthoredCaption = text.GetText();
		if (labels) m_sAuthoredLabels = labels.GetText();
	}

	void Show(string caption, string labels)
	{
		if (caption.IsEmpty()) caption = m_sAuthoredCaption;
		if (labels.IsEmpty()) labels = m_sAuthoredLabels;
		m_Text.SetText(caption);
		if (m_Labels) m_Labels.SetText(labels);
		m_Container.SetVisible(true);
	}

	void Hide()
	{
		m_Container.SetVisible(false);
	}
}

class MS_ScreenText
{
	static const ResourceName DEFAULT_LAYOUT = "{3B35DA1F99B1482E}UI/layouts/MS_ScreenText.layout";
	static const ResourceName LOCATION_LAYOUT = "{5B74E6E53BE5474D}UI/Layouts/MS_ScreenTextLocation.layout";
	protected Widget m_Root;
	protected Widget m_DetailRow;
	protected TextWidget m_DetailText;
	protected MS_ScreenTextComponent m_Settings;
	protected ref array<MS_ScreenTextAnimationComponent> m_Animations = {};
	protected ref array<ref MS_ScreenTextRow> m_Rows = {};
	protected ResourceName m_rLayout;
	protected ResourceName m_rFailedLayout;
	protected string m_sCaption;
	protected string m_sLabels;
	protected string m_sDetail;
	protected float m_fOpacity;
	protected int m_iZOrder;

	void MS_ScreenText(int zOrder = 700)
	{
		m_iZOrder = zOrder;
	}

	float GetLayoutDuration(ResourceName layout)
	{
		if (!Load(layout)) return 0;
		return m_Settings.m_fDurationSeconds;
	}

	// Negative elapsed shows the settled layout, for appearance previews.
	bool ShowLayout(ResourceName layout, float elapsed = -1, bool timed = true, float fadeElapsed = -1)
	{
		if (!Load(layout)) return false;
		float duration = m_Settings.m_fDurationSeconds;
		float fadeSeconds = m_Settings.m_fFadeOutSeconds;
		float timeLeft = duration - elapsed;
		if (fadeElapsed >= 0) timeLeft = fadeSeconds - fadeElapsed;
		if (timed && (duration <= 0 || timeLeft <= 0))
		{
			Hide();
			return false;
		}
		m_Root.SetOpacity(m_fOpacity);
		foreach (MS_ScreenTextAnimationComponent animation : m_Animations) animation.Update(elapsed);
		if (elapsed >= 0 && timed && fadeSeconds > 0)
			m_Root.SetOpacity(m_Root.GetOpacity() * Math.Clamp(timeLeft / fadeSeconds, 0, 1));
		m_Root.SetVisible(true);
		return true;
	}

	bool ShowLocation(string name, string details, float elapsed, bool timed = true, float fadeElapsed = -1)
	{
		if (!ShowLayout(LOCATION_LAYOUT, elapsed, timed, fadeElapsed)) return false;
		if (name == m_sCaption && details == m_sLabels) return true;
		TextWidget nameWidget = TextWidget.Cast(m_Root.FindAnyWidget("LocationName"));
		TextWidget detailsWidget = TextWidget.Cast(m_Root.FindAnyWidget("LocationDetails"));
		if (!nameWidget || !detailsWidget)
			return RejectLayout(LOCATION_LAYOUT, "location card requires LocationName and LocationDetails text widgets");
		nameWidget.SetText(name);
		nameWidget.SetVisible(!name.IsEmpty());
		detailsWidget.SetText(details);
		m_sCaption = name;
		m_sLabels = details;
		return true;
	}

	bool Show(ResourceName layout, string caption = "", float elapsed = -1, bool timed = true, string labels = "", string detail = "")
	{
		if (layout.IsEmpty()) layout = DEFAULT_LAYOUT;
		if (!ShowLayout(layout, elapsed, timed)) return false;
		bool changed = m_Rows.IsEmpty() || caption != m_sCaption || labels != m_sLabels || detail != m_sDetail;
		if (m_Rows.IsEmpty())
		{
			Widget row = m_Root.FindAnyWidget("MessageRow0");
			bool numbered = row != null;
			if (!numbered) row = m_Root;
			while (row)
			{
				TextWidget text = TextWidget.Cast(row.FindAnyWidget("MessageText"));
				TextWidget rowLabels = TextWidget.Cast(row.FindAnyWidget("MessageLabels"));
				if (!text) return RejectLayout(layout, "results require MessageText in the root or each numbered MessageRow");
				m_Rows.Insert(new MS_ScreenTextRow(row, text, rowLabels));
				if (!numbered) break;
				row = m_Root.FindAnyWidget(string.Format("MessageRow%1", m_Rows.Count()));
			}
		}
		if (changed)
		{
			m_sCaption = caption;
			m_sLabels = labels;
			m_sDetail = detail;
			if (m_DetailRow)
			{
				m_DetailRow.SetVisible(!detail.IsEmpty());
				if (m_DetailText) m_DetailText.SetText(detail);
			}
			else if (!detail.IsEmpty())
			{
				if (caption.IsEmpty()) caption = detail;
				else caption = detail + "\n" + caption;
			}
			array<string> captions = {};
			array<string> labelRows = {};
			if (m_Root.FindAnyWidget("MessageRow0"))
			{
				caption.Split("<br/>", captions, false);
				labels.Split("<br/>", labelRows, false);
			}
			else
			{
				captions.Insert(caption);
				labelRows.Insert(labels);
			}
			for (int i = 0; i < m_Rows.Count(); i++)
			{
				if ((caption.IsEmpty() && !detail.IsEmpty()) || (!caption.IsEmpty() && i >= captions.Count()))
				{
					m_Rows[i].Hide();
					continue;
				}
				string rowCaption = "";
				string rowLabel = "";
				if (i < captions.Count()) rowCaption = captions[i];
				if (i < labelRows.Count()) rowLabel = labelRows[i];
				m_Rows[i].Show(rowCaption, rowLabel);
			}
		}
		return true;
	}

	protected bool Load(ResourceName layout)
	{
		if (m_Root && layout == m_rLayout) return true;
		if (layout.IsEmpty())
		{
			if (m_Root) Stop();
			return false;
		}
		if (!GetGame() || System.IsConsoleApp() || !GetGame().GetWorkspace()) return false;
		if (layout == m_rFailedLayout)
		{
			Hide();
			return false;
		}
		if (m_Root) Stop();
		m_Root = GetGame().GetWorkspace().CreateWidgets(layout);
		if (!m_Root) return RejectLayout(layout, "could not create widgets");
		m_Root.SetVisible(false);
		m_rLayout = layout;
		m_Settings = MS_ScreenTextComponent.Cast(m_Root.FindHandler(MS_ScreenTextComponent));
		if (!m_Settings) return RejectLayout(layout, "requires MS_ScreenTextComponent on the root");
		m_DetailRow = m_Root.FindAnyWidget("ResultDetailRow");
		if (m_DetailRow) m_DetailText = TextWidget.Cast(m_DetailRow.FindAnyWidget("ResultDetail"));
		m_fOpacity = m_Root.GetOpacity();
		if (!CollectAnimations(m_Root)) return RejectLayout(layout, "Pop animation requires a ScaleWidget");
		m_Root.SetZOrder(m_iZOrder);
		return true;
	}

	protected bool CollectAnimations(Widget widget)
	{
		MS_ScreenTextAnimationComponent animation = MS_ScreenTextAnimationComponent.Cast(widget.FindHandler(MS_ScreenTextAnimationComponent));
		if (animation)
		{
			if (!animation.Initialize(widget)) return false;
			m_Animations.Insert(animation);
		}
		for (Widget child = widget.GetChildren(); child; child = child.GetSibling())
		{
			if (!CollectAnimations(child)) return false;
		}
		return true;
	}

	protected bool RejectLayout(ResourceName layout, string reason)
	{
		PrintFormat("MS_UI invalid screen text layout=%1: %2", layout, reason, level: LogLevel.ERROR);
		Stop();
		m_rFailedLayout = layout;
		return false;
	}

	void Hide()
	{
		if (m_Root) m_Root.SetVisible(false);
	}

	void FinishEntrance()
	{
		foreach (MS_ScreenTextAnimationComponent animation : m_Animations) animation.Update(-1);
	}

	void SetLayoutOpacity(float opacity)
	{
		if (m_Root) m_Root.SetOpacity(m_fOpacity * opacity);
	}

	void Stop()
	{
		m_Animations.Clear();
		m_Rows.Clear();
		if (m_Root) m_Root.RemoveFromHierarchy();
		m_Root = null;
		m_DetailRow = null;
		m_DetailText = null;
		m_Settings = null;
		m_rLayout = "";
		m_sCaption = "";
		m_sLabels = "";
		m_sDetail = "";
	}

	void ~MS_ScreenText()
	{
		Stop();
	}
}
