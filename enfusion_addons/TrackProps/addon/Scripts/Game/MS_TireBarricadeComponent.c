[ComponentEditorProps(category: "GameScripted/TrackProps", description: "Joins two duckboards around the tire stacks. Both boards release when a stack empties or a board breaks.")]
class MS_TireBarricadeComponentClass : ScriptComponentClass {}

class MS_TireBarricadeComponent : ScriptComponent
{
	[Attribute("0", UIWidgets.CheckBox, "Swap the painted ❰ and ❱ arrows so they point the other way.", category: "Barricade")]
	protected bool m_bFlipArrows;

	[Attribute("20000", UIWidgets.EditBox, "How hard the spring between the two boards pulls them onto the tires, in newtons. 1000 is about the weight of 100 kg. Past 30000 the boards are pushed into the tires.", params: "0 30000", category: "Barricade")]
	protected float m_fSqueezeForce;

	[Attribute("80000", UIWidgets.EditBox, "Force in newtons that breaks each board's ground bolt. Each tire releases at half this force.", params: "1 250000", category: "Barricade")]
	protected float m_fBoltStrength;

	// Bolt Strength over Bolt Stretch past about 1000000 N per metre makes the spring throw the barricade.
	[Attribute("0.25", UIWidgets.EditBox, "Board travel in metres to reach the breakaway force. Tires allow four times this travel sideways and settle freely vertically.", params: "0.25 2", category: "Barricade")]
	protected float m_fBoltStretch;

	[Attribute("10", UIWidgets.EditBox, "Seconds to allow natural settling before checking whether the supported barricade can sleep.", params: "1 300", category: "Barricade")]
	protected float m_fSettleTimeout;

	// Lower values slow the boards more as the spring closes them; this closes at about 2 mph at the default squeeze.
	protected static const float SPRING_DAMPING = 0.0000064;
	// Metres the boards may close from where they are placed.
	protected static const float SPRING_TRAVEL = 0.05;
	protected static const int AXIS_UP = 1;
	protected static const int AXIS_ACROSS = 2;
	protected static const int SUPPORT_CHECK_MS = 100;

	protected ref array<IEntity> m_aBoards = {};
	protected ref array<MS_LooseTirePileComponent> m_aStacks = {};
	protected ref array<IEntity> m_aAwake = {};
	protected PhysicsJoint m_Spring;
	protected bool m_bTornDown;
	protected bool m_bAssembled;
	protected int m_iQueuedDelay = -1;
	protected float m_fCheckSleepAt;
	protected vector m_aPlaced[4];

	override void OnPostInit(IEntity owner)
	{
		if (SCR_Global.IsEditMode(owner))
			return;

		if (!Replication.IsClient())
			SetEventMask(owner, EntityEvent.INIT);
		GetGame().GetCallqueue().CallLater(Assemble);
	}

	protected void CollectParts(IEntity owner, bool collectStacks)
	{
		for (IEntity child = owner.GetChildren(); child; child = child.GetSibling())
		{
			if (child.GetPhysics() && child.GetPhysics().IsDynamic())
				m_aBoards.Insert(child);
			else if (collectStacks)
			{
				MS_LooseTirePileComponent pile = MS_LooseTirePileComponent.Cast(child.FindComponent(MS_LooseTirePileComponent));
				if (pile)
					m_aStacks.Insert(pile);
			}
		}
	}

	override void EOnInit(IEntity owner)
	{
		// Record the authored supports before a part can move or disappear during deferred assembly.
		CollectParts(owner, true);
		if (BoardsHavePhysics())
		{
			foreach (MS_LooseTirePileComponent pile : m_aStacks)
				pile.BindBoards(this, m_aBoards[0], m_aBoards[1]);
		}
	}

	protected void PaintArrows(IEntity entity)
	{
		for (IEntity child = entity.GetChildren(); child; child = child.GetSibling())
		{
			ST_SurfaceTextComponent label = ST_SurfaceTextComponent.Cast(child.FindComponent(ST_SurfaceTextComponent));
			if (label)
			{
				string flipped;
				if (m_bFlipArrows)
				{
					flipped = label.GetText();
					flipped.Replace("❰", "\t");
					flipped.Replace("❱", "❰");
					flipped.Replace("\t", "❱");
				}
				label.SetTextOverride(flipped);
			}
			PaintArrows(child);
		}
	}

	protected void Assemble()
	{
		IEntity owner = GetOwner();
		// Boards leave the hierarchy below, so their labels are flipped first.
		if (m_bFlipArrows)
			PaintArrows(owner);
		bool client = Replication.IsClient();
		if (client)
			CollectParts(owner, false);
		foreach (IEntity board : m_aBoards)
		{
			if (board && board.GetParent() == owner)
				owner.RemoveChild(board, true);
		}
		MS_LooseTirePileComponent.GetFrame(owner, m_aPlaced);
		m_bAssembled = true;

		if (!client && !JoinBoards())
			Release();
	}

	//! Game Master moves the barricade by resetting its transform on every machine. Each stack carries its own tires.
	override protected void OnTransformResetImpl(TransformResetParams params)
	{
		super.OnTransformResetImpl(params);
		if (!m_bAssembled || params.IsCorrection())
			return;

		IEntity owner = GetOwner();
		vector placed[4];
		MS_LooseTirePileComponent.GetFrame(owner, placed);
		foreach (IEntity board : m_aBoards)
		{
			if (board && !board.IsDeleted() && board.GetParent() != owner)
				MS_LooseTirePileComponent.Carry(board, m_aPlaced, placed);
		}
		Math3D.MatrixCopy(placed, m_aPlaced);
	}

	protected bool JoinBoards()
	{
		if (m_aBoards.Count() != 2)
		{
			Print("MS_TireBarricadeComponent: needs exactly two duckboards", LogLevel.ERROR);
			return false;
		}

		if (!StacksHaveSupport())
			return false;

		Squeeze();
		if (!m_Spring)
			return false;

		foreach (IEntity board : m_aBoards)
		{
			MS_TireBarricadePartComponent part = MS_TireBarricadePartComponent.Find(board);
			if (!part || !part.Watch(this))
				return false;
			board.GetPhysics().SetActive(ActiveState.ACTIVE);
		}
		QueueSupportCheck();
		return true;
	}

	void QueueSupportCheck(int delay = SUPPORT_CHECK_MS)
	{
		if (!m_Spring || (m_iQueuedDelay >= 0 && m_iQueuedDelay <= delay))
			return;
		ScriptCallQueue queue = GetGame().GetCallqueue();
		if (m_iQueuedDelay >= 0)
			queue.Remove(CheckStacks);
		m_iQueuedDelay = delay;
		queue.CallLater(CheckStacks, delay);
	}

	protected bool BoardsHavePhysics()
	{
		return m_aBoards.Count() == 2 && m_aBoards[0] && m_aBoards[0].GetPhysics() && m_aBoards[1] && m_aBoards[1].GetPhysics();
	}

	protected bool StacksHaveSupport(bool collectAllAwake = false)
	{
		m_aAwake.Clear();
		if (!BoardsHavePhysics() || m_aStacks.IsEmpty())
			return false;
		foreach (IEntity board : m_aBoards)
		{
			if (board.GetPhysics().IsActive())
			{
				m_aAwake.Insert(board);
				if (!collectAllAwake)
					break;
			}
		}
		vector front[4], back[4];
		m_aBoards[0].GetWorldTransform(front);
		m_aBoards[1].GetWorldTransform(back);
		foreach (MS_LooseTirePileComponent pile : m_aStacks)
		{
			if (!pile || !pile.SupportsBoards(front, back, m_aAwake, collectAllAwake))
				return false;
		}
		return true;
	}

	protected void CheckStacks()
	{
		m_iQueuedDelay = -1;
		float now = GetOwner().GetWorld().GetWorldTime();
		bool checkSleep = m_fCheckSleepAt > 0 && now >= m_fCheckSleepAt;
		if (!StacksHaveSupport(checkSleep))
		{
			Release();
			return;
		}
		if (m_aAwake.IsEmpty())
		{
			m_fCheckSleepAt = 0;
			return;
		}
		if (checkSleep)
		{
			// Contact impulses can keep a whole row awake even when the bolts hold it in place.
			foreach (IEntity part : m_aAwake)
				part.GetPhysics().SetSleepingTreshold(1.5, 3.0);
		}
		if (checkSleep || m_fCheckSleepAt == 0)
			m_fCheckSleepAt = now + m_fSettleTimeout * 1000;
		QueueSupportCheck();
	}

	void BreakApart()
	{
		if (!m_bTornDown)
			Release();
	}

	protected void Release()
	{
		foreach (MS_LooseTirePileComponent pile : m_aStacks)
		{
			if (pile)
				pile.StopWatching();
		}
		if (m_Spring && BoardsHavePhysics())
			m_Spring.Destroy();
		m_Spring = null;
		foreach (IEntity board : m_aBoards)
		{
			if (!board)
				continue;
			MS_TireBarricadePartComponent part = MS_TireBarricadePartComponent.Find(board);
			if (part)
				part.StopWatching();
			Physics body = board.GetPhysics();
			if (!body)
				continue;
			// Destroying a joint leaves a sleeping board suspended until its body wakes.
			if (!m_bTornDown && !board.IsDeleted())
				body.SetActive(ActiveState.ACTIVE);
		}
		m_aStacks.Clear();
		m_aAwake.Clear();
		if (GetGame())
			GetGame().GetCallqueue().Remove(CheckStacks);
	}

	// Anchor each tire independently. Restraining only the boards lets neighbouring stacks walk out between them.
	PhysicsJoint Bolt(MS_TireBarricadePartComponent part)
	{
		IEntity entity = part.GetOwner();
		Physics body = entity.GetPhysics();
		if (!body)
			return null;
		bool board = MS_TireBarricadeBoardComponent.Cast(part) != null;
		vector transform[4], anchor[4], local[4];
		body.GetDirectWorldTransform(transform);
		Math3D.MatrixIdentity4(anchor);
		float strength = m_fBoltStrength;
		float stretch = m_fBoltStretch;
		if (board)
		{
			vector up = transform[0].Normalized();
			if (up[1] < 0)
				up = up * -1;
			// The duckboard's collider is 1.25 m tall and 0.1 m thick before scaling, outward from the board's origin.
			anchor[3] = entity.GetOrigin() + (transform[1].Normalized() * 0.05 - up * 0.625) * entity.GetScale();
		}
		else
		{
			anchor[3] = transform[3];
			strength *= 0.5;
			stretch *= 4;
		}
		Math3D.MatrixInvMultiply4(transform, anchor, local);
		// The engine snaps a joint on the impulse it carries in one fixed physics step.
		Physics6DOFSpringJoint bolt = PhysicsJoint.Create6DOFSpring(entity, null, local, anchor, false, strength * PhysicsWorld.GetTimeSlice(entity));
		if (!bolt)
		{
			Print("MS_TireBarricadeComponent: could not anchor a barricade part", LogLevel.ERROR);
			return null;
		}

		for (int axis = 0; axis < 6; axis++)
			bolt.SetLimit(axis, 1, -1);
		float stiffness = strength / stretch;
		bolt.SetSpring(0, stiffness, 1);
		if (board)
			bolt.SetSpring(AXIS_UP, stiffness, 1);
		bolt.SetSpring(2, stiffness, 1);
		return bolt;
	}

	// One joint keeps the boards parallel and in line, like through bolts, and its spring pulls them together.
	protected void Squeeze()
	{
		IEntity front = m_aBoards[0];
		IEntity back = m_aBoards[1];
		vector across = back.GetOrigin() - front.GetOrigin();
		float gap = across.NormalizeSize();
		// Native joint points use unscaled physics frames, relative to the centres of mass.
		vector frontTransform[4], backTransform[4], anchor[4], frontFrame[4], backFrame[4];
		front.GetPhysics().GetDirectWorldTransform(frontTransform);
		back.GetPhysics().GetDirectWorldTransform(backTransform);
		Math3D.DirectionAndUpMatrix(across, vector.Up, anchor);
		anchor[3] = front.GetOrigin();
		Math3D.MatrixInvMultiply4(frontTransform, anchor, frontFrame);
		anchor[3] = back.GetOrigin();
		Math3D.MatrixInvMultiply4(backTransform, anchor, backFrame);
		// Unbreakable: native destruction deletes a broken board, and its joint with it.
		Physics6DOFSpringJoint spring = PhysicsJoint.Create6DOFSpring(front, back, frontFrame, backFrame, false, -1);
		if (!spring)
		{
			Print("MS_TireBarricadeComponent: could not join the duckboards", LogLevel.ERROR);
			return;
		}

		spring.SetLinearLimits(vector.Zero, vector.Zero);
		spring.SetAngularLimits(vector.Zero, vector.Zero);
		// The spring resists opening and a hard stop limits closing to SPRING_TRAVEL.
		spring.SetLimit(AXIS_ACROSS, gap - SPRING_TRAVEL, gap + 100);
		// The spring rests where the two points meet, so its pull falls only slightly as the boards close onto the tires.
		spring.SetSpring(AXIS_ACROSS, m_fSqueezeForce / gap, SPRING_DAMPING);
		m_Spring = spring;
	}

	override void OnDelete(IEntity owner)
	{
		m_bTornDown = true;
		if (GetGame())
			GetGame().GetCallqueue().Remove(Assemble);

		if (Replication.IsClient())
			return;

		Release();
		foreach (IEntity board : m_aBoards)
		{
			if (board && !board.IsDeleted() && board.GetParent() != owner)
				RplComponent.DeleteRplEntity(board, false);
		}
	}

#ifdef WORKBENCH
	protected bool m_bArrowsPending = true;

	override int _WB_GetAfterWorldUpdateSpecs(IEntity owner, IEntitySource src)
	{
		return EEntityFrameUpdateSpecs.CALL_ALWAYS;
	}

	override bool _WB_OnKeyChanged(IEntity owner, BaseContainer src, string key, BaseContainerList ownerContainers, IEntity parent)
	{
		m_bArrowsPending = true;
		return false;
	}

	// Paints after creation or an edit, once the child labels exist.
	override void _WB_AfterWorldUpdate(IEntity owner, float timeSlice)
	{
		if (!m_bArrowsPending || !SCR_Global.IsEditMode())
			return;
		m_bArrowsPending = false;
		BaseContainer source = GetComponentSource(owner);
		if (source)
			source.Get("m_bFlipArrows", m_bFlipArrows);
		PaintArrows(owner);
	}
#endif
}

[ComponentEditorProps(category: "GameScripted/TrackProps", description: "Reports changes in physics activity, teleports and removal to the owning barricade.")]
class MS_TireBarricadePartComponentClass : ScriptComponentClass {}

class MS_TireBarricadePartComponent : ScriptComponent
{
	protected MS_TireBarricadeComponent m_Barricade;
	protected PhysicsJoint m_Bolt;

	override void OnPostInit(IEntity owner)
	{
		if (Replication.IsClient() && !SCR_Global.IsEditMode(owner))
			SetEventMask(owner, EntityEvent.INIT);
	}

	override void EOnInit(IEntity owner)
	{
		// A proxy can arrive detached. Only the server has the joints that keep the row in place.
		RplComponent rpl = RplComponent.Cast(owner.FindComponent(RplComponent));
		if (rpl && rpl.IsProxy() && owner.GetPhysics())
			owner.GetPhysics().ChangeSimulationState(SimulationState.COLLISION);
	}

	static MS_TireBarricadePartComponent Find(IEntity part)
	{
		return MS_TireBarricadePartComponent.Cast(part.FindComponent(MS_TireBarricadePartComponent));
	}

	bool Watch(MS_TireBarricadeComponent barricade)
	{
		m_Bolt = barricade.Bolt(this);
		if (!m_Bolt)
			return false;
		m_Barricade = barricade;
		SetEventMask(GetOwner(), EntityEvent.PHYSICSACTIVE);
		return true;
	}

	void StopWatching()
	{
		m_Barricade = null;
		ClearEventMask(GetOwner(), EntityEvent.PHYSICSACTIVE);
		Physics body = GetOwner().GetPhysics();
		if (!body)
			return;
		if (m_Bolt)
			m_Bolt.Destroy();
		m_Bolt = null;
		body.SetSleepingTreshold(0.4, 1.0);
	}

	override void EOnPhysicsActive(IEntity owner, bool activeState)
	{
		if (!m_Barricade)
			return;
		if (!activeState && owner.GetPhysics())
			owner.GetPhysics().SetSleepingTreshold(0.4, 1.0);
		m_Barricade.QueueSupportCheck();
	}

	override void OnTransformResetImpl(TransformResetParams params)
	{
		super.OnTransformResetImpl(params);
		if (!m_Barricade)
			return;
		// Game Master carries the detached parts, but their world anchors stay behind.
		if (!params.IsCorrection() && m_Bolt)
		{
			m_Bolt.Destroy();
			m_Bolt = m_Barricade.Bolt(this);
			if (!m_Bolt)
			{
				m_Barricade.BreakApart();
				return;
			}
		}
		m_Barricade.QueueSupportCheck(0);
	}

	override void OnDelete(IEntity owner)
	{
		if (m_Barricade)
			m_Barricade.QueueSupportCheck(0);
	}
}

class MS_TireBarricadeBoardComponentClass : MS_TireBarricadePartComponentClass {}

class MS_TireBarricadeBoardComponent : MS_TireBarricadePartComponent
{
	override void OnDelete(IEntity owner)
	{
		// Release before deletion so the spring cannot launch the other board.
		if (m_Barricade)
			m_Barricade.BreakApart();
	}
}
