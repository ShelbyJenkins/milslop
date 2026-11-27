// Shared by the two hosted pad fixtures. A checkpoint compares real entities
// on each peer; it does not compare process-local EntityIDs or echoed counts.
class MP_PeerValidationComponentClass : SCR_BaseGameModeComponentClass {}

class MP_PeerValidationComponent : SCR_BaseGameModeComponent
{
	static MP_PeerValidationComponent Active;
	[RplProp()] protected int m_iRevision;
	[RplProp()] protected string m_sCheckpoint;
	[RplProp()] protected ref array<RplId> m_aIds = {};
	[RplProp()] protected ref array<ResourceName> m_aPrefabs = {};
	[RplProp()] protected ref array<RplId> m_aSeats = {};
	[RplProp()] protected ref array<int> m_aStates = {};
	[RplProp()] protected ref array<RplId> m_aRemoved = {};
	[RplProp()] protected bool m_bCheckpointReady;
	[RplProp()] protected bool m_bInitialDelivery;
	[RplProp()] protected bool m_bComplete;
	[RplProp()] protected int m_iFailed;
	protected int m_iPassed;
	protected int m_iCheckpoints;
	protected int m_iLocalRevision;
	protected int m_iObservations;
	protected float m_fTick;
	protected float m_fWait;
	protected float m_fLocalWait;
	protected float m_fMatched;
	protected float m_fDeliveryDeadlineMs;
	protected float m_fDeliveryPoll;
	protected bool m_bWaiting;
	protected bool m_bReportedCompletion;
	protected ref array<int> m_aPeers = {};
	protected ref array<int> m_aReported = {};
	protected ref array<int> m_aDelivered = {};
	protected ref array<RplId> m_aPrevious = {};
	protected ref set<RplId> m_Seen = new set<RplId>();
	protected ref array<IEntity> m_aCensus = {};
	protected VDEP_PlayArea m_ObservationArea;

	string ValidationSuite() { return "pads"; }
	protected bool IsPeerCheckpointReady(out string reason) { return true; }
	protected void OnPeerCheckpointFinished() {}

	override void OnGameModeStart()
	{
		super.OnGameModeStart();
		Active = this;
		VDEP_SpawnGeometryComponent geometry = VDEP_SpawnGeometryComponent.Cast(GetOwner().FindComponent(VDEP_SpawnGeometryComponent));
		if (geometry) m_ObservationArea = geometry.GetPlayArea();
		SetEventMask(GetOwner(), EntityEvent.FRAME);
	}

	override void OnDelete(IEntity owner)
	{
		if (Active == this) Active = null;
		super.OnDelete(owner);
	}

	protected void RecordHost(string name, bool passed, string detail = "")
	{
		if (passed)
		{
			m_iPassed++;
			return;
		}
		m_iFailed++;
		PrintFormat("MP_VALIDATION suite=%1 peer=host event=case check=%2 result=FAIL detail=%3", ValidationSuite(), name, detail, level: LogLevel.ERROR);
	}

	protected RplId ActorId(IEntity actor)
	{
		if (!actor || actor.IsDeleted()) return RplId.Invalid();
		RplComponent rpl = RplComponent.Cast(actor.FindComponent(RplComponent));
		if (rpl) return rpl.Id();
		return RplId.Invalid();
	}

	protected RplId SeatedIn(IEntity actor)
	{
		SCR_CompartmentAccessComponent access = SCR_CompartmentAccessComponent.Cast(actor.FindComponent(SCR_CompartmentAccessComponent));
		if (access) return ActorId(access.GetVehicle());
		return RplId.Invalid();
	}

	protected int ActorState(IEntity actor)
	{
		int state;
		CarControllerComponent controller = CarControllerComponent.Cast(actor.FindComponent(CarControllerComponent));
		if (controller && controller.IsEngineOn()) state = 1;
		SCR_DamageManagerComponent damage = SCR_DamageManagerComponent.GetDamageManager(actor);
		if (damage && damage.IsDestroyed()) state += 2;
		return state;
	}

	protected array<IEntity> Census()
	{
		m_aCensus.Clear();
		if (m_ObservationArea)
			GetGame().GetWorld().QueryEntitiesBySphere(m_ObservationArea.GetCentre(), m_ObservationArea.GetBoundingRadius(), CollectActor);
		return m_aCensus;
	}

	protected bool CollectActor(IEntity actor)
	{
		if (!actor || actor.IsDeleted() || m_aCensus.Contains(actor)) return true;
		if (!Vehicle.Cast(actor) && !ChimeraCharacter.Cast(actor)) return true;
		if (GetGame().GetPlayerManager().GetPlayerIdFromControlledEntity(actor) > 0) return true;
		if (!m_ObservationArea.Contains(actor.GetOrigin())) return true;
		m_aCensus.Insert(actor);
		// Seated actors may be absent from the spatial query's own results.
		BaseCompartmentManagerComponent compartments = BaseCompartmentManagerComponent.Cast(actor.FindComponent(BaseCompartmentManagerComponent));
		array<BaseCompartmentSlot> slots = {};
		if (compartments) compartments.GetCompartments(slots);
		foreach (BaseCompartmentSlot slot : slots)
			if (slot) CollectActor(slot.GetOccupant());
		return true;
	}

	protected void BeginPeerCheckpoint(string name)
	{
		m_sCheckpoint = name;
		m_fWait = 0;
		m_bWaiting = true;
		m_bCheckpointReady = false;
		m_bInitialDelivery = m_iCheckpoints == 0;
		if (m_bInitialDelivery) m_fDeliveryDeadlineMs = GetGame().GetWorld().GetWorldTime() + 30000;
		m_aReported.Clear();
		if (m_aPeers.IsEmpty()) GetGame().GetPlayerManager().GetPlayers(m_aPeers);
		PublishSnapshot();
	}

	protected void PublishSnapshot()
	{
		m_aIds.Clear(); m_aPrefabs.Clear(); m_aSeats.Clear(); m_aStates.Clear(); m_aRemoved.Clear();
		foreach (IEntity actor : Census())
		{
			m_aIds.Insert(ActorId(actor));
			m_aPrefabs.Insert(actor.GetPrefabData().GetPrefabName());
			m_aSeats.Insert(SeatedIn(actor));
			m_aStates.Insert(ActorState(actor));
		}
		foreach (RplId previous : m_aPrevious)
			if (!m_aIds.Contains(previous)) m_aRemoved.Insert(previous);
		foreach (int peer : m_aPeers) PinPeerActors(peer);
		m_aReported.Clear();
		m_aDelivered.Clear();
		m_iRevision++;
		Replication.BumpMe();
	}

	protected bool PinPeerActors(int playerId, string deliveryReason = "")
	{
		PlayerController controller = GetGame().GetPlayerManager().GetPlayerController(playerId);
		RplIdentity identity = RplIdentity.Invalid();
		if (controller) identity = controller.GetRplIdentity();
		bool connected = identity.IsValid() && (identity == RplIdentity.Local() || Replication.GetConnectionStats(identity) != null);
		int nodes;
		if (connected)
		{
			foreach (RplId id : m_aIds)
			{
				RplComponent rpl = RplComponent.Cast(Replication.FindItem(id));
				if (!rpl || !rpl.GetNode()) continue;
				nodes++;
				// The base-game editor uses false here to prevent stream-out.
				if (identity != RplIdentity.Local()) rpl.EnableStreamingConNode(identity, false);
			}
		}
		bool delivered = connected && nodes == m_aIds.Count();
		if (!delivered && !deliveryReason.IsEmpty())
			PrintFormat("MP_VALIDATION suite=%1 event=stream_request revision=%2 player=%3 identity=%4 controller=%5 connection=%6 nodes=%7/%8 reason=%9",
				ValidationSuite(), m_iRevision, playerId, identity.AsString(), controller != null, connected, nodes, m_aIds.Count(), deliveryReason);
		return delivered;
	}

	protected bool Matches(out string reason, bool requireSeen)
	{
		if (!m_ObservationArea || m_aIds.Count() != m_aPrefabs.Count()
			|| m_aIds.Count() != m_aSeats.Count() || m_aIds.Count() != m_aStates.Count())
		{
			reason = "snapshot_not_ready";
			return false;
		}
		array<IEntity> actors = Census();
		if (actors.Count() != m_aIds.Count())
		{
			reason = string.Format("actor_count expected=%1 observed=%2", m_aIds.Count(), actors.Count());
			return false;
		}
		foreach (IEntity actor : actors)
		{
			RplId id = ActorId(actor);
			int index = m_aIds.Find(id);
			if (id == RplId.Invalid() || index < 0)
			{
				reason = string.Format("unexpected_or_unreplicated_actor id=%1 prefab=%2", id, actor.GetPrefabData().GetPrefabName());
				return false;
			}
			if (actor.GetPrefabData().GetPrefabName() != m_aPrefabs[index]
				|| ActorState(actor) != m_aStates[index] || SeatedIn(actor) != m_aSeats[index])
			{
				reason = string.Format("actor_state id=%1 expected_prefab=%2 observed_prefab=%3 expected_state=%4 observed_state=%5 expected_seat=%6 observed_seat=%7",
					id, m_aPrefabs[index], actor.GetPrefabData().GetPrefabName(), m_aStates[index], ActorState(actor), m_aSeats[index], SeatedIn(actor));
				return false;
			}
			m_Seen.Insert(id);
		}
		foreach (RplId removed : m_aRemoved)
		{
			if (Replication.FindItem(removed) || (requireSeen && !m_Seen.Contains(removed)))
			{
				reason = string.Format("removed_actor_present_or_never_seen id=%1 seen=%2", removed, m_Seen.Contains(removed));
				return false;
			}
		}
		reason = "replicated_roster_matches";
		return true;
	}

	protected string DescribeCensusActor(IEntity actor)
	{
		if (!actor) return "entity=0";
		return string.Format("entity=1 origin=%1 loaded=%2 deleted=%3 in_area=%4 in_census=%5 sphere_distance=%6 player=%7",
			actor.GetOrigin(), actor.IsLoaded(), actor.IsDeleted(), m_ObservationArea.Contains(actor.GetOrigin()),
			m_aCensus.Contains(actor), vector.Distance(actor.GetOrigin(), m_ObservationArea.GetCentre()),
			GetGame().GetPlayerManager().GetPlayerIdFromControlledEntity(actor));
	}

	protected void ReportCensusMismatch()
	{
		PrintFormat("MP_VALIDATION suite=%1 event=census revision=%2 check=%3 centre=%4 radius=%5 expected=%6 observed=%7",
			ValidationSuite(), m_iRevision, m_sCheckpoint, m_ObservationArea.GetCentre(), m_ObservationArea.GetBoundingRadius(), m_aIds.Count(), m_aCensus.Count());
		foreach (int index, RplId id : m_aIds)
		{
			RplComponent rpl = RplComponent.Cast(Replication.FindItem(id));
			IEntity expectedActor = null;
			if (rpl) expectedActor = rpl.GetEntity();
			PrintFormat("MP_VALIDATION suite=%1 event=census_expected revision=%2 id=%3 prefab=%4 rpl=%5 %6",
				ValidationSuite(), m_iRevision, id, m_aPrefabs[index], rpl != null, DescribeCensusActor(expectedActor));
		}
		foreach (IEntity observedActor : m_aCensus)
			PrintFormat("MP_VALIDATION suite=%1 event=census_observed revision=%2 id=%3 prefab=%4 %5",
				ValidationSuite(), m_iRevision, ActorId(observedActor), observedActor.GetPrefabData().GetPrefabName(), DescribeCensusActor(observedActor));
	}

	void ReceiveObservation(int revision, int playerId, bool passed, string reason, bool initialDelivery = false)
	{
		if (!Replication.IsServer() || !m_bWaiting || revision != m_iRevision || !m_aPeers.Contains(playerId)) return;
		if (initialDelivery)
		{
			if (!m_bInitialDelivery) return;
			// Retry after a round trip through the client's own controller, independently of snapshot changes.
			bool requested = PinPeerActors(playerId, reason);
			if (requested && passed && !m_aDelivered.Contains(playerId)) m_aDelivered.Insert(playerId);
			return;
		}
		if (!m_bCheckpointReady || m_bInitialDelivery || m_aReported.Contains(playerId)) return;
		m_aReported.Insert(playerId);
		RecordHost(m_sCheckpoint + "_peer_" + playerId, passed, reason);
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		m_fTick += timeSlice;
		if (m_fTick < 0.1) return;
		float elapsed = m_fTick; m_fTick = 0;
		if (m_bComplete)
		{
			if (!m_bReportedCompletion) ReportCompletion();
			return;
		}
		if (Replication.IsServer() && m_bWaiting)
		{
			m_fWait += elapsed;
			string changed;
			if (!Matches(changed, false)) PublishSnapshot();
			if (!m_bCheckpointReady)
			{
				string readiness;
				bool ready = IsPeerCheckpointReady(readiness);
				if (ready || m_fWait >= 10)
				{
					if (!ready) RecordHost(m_sCheckpoint + "_ready", false, readiness);
					// Actors stream during preparation; peer deadlines start after startup settles.
					m_bCheckpointReady = true;
					m_fWait = 0;
					Replication.BumpMe();
				}
			}
		}
		SCR_PlayerController player = SCR_PlayerController.Cast(GetGame().GetPlayerController());
		if (m_bInitialDelivery && m_iRevision > 0)
		{
			m_fDeliveryPoll -= elapsed;
			if (player && player.GetPlayerId() > 0 && m_fDeliveryPoll <= 0)
			{
				m_fDeliveryPoll = 1;
				string deliveryReason;
				bool delivered = Matches(deliveryReason, true);
				if (Replication.IsServer()) ReceiveObservation(m_iRevision, player.GetPlayerId(), delivered, deliveryReason, true);
				else player.MP_ReportPeerValidation(m_iRevision, delivered, deliveryReason, true);
			}
			if (Replication.IsServer() && m_bWaiting && m_bCheckpointReady
				&& (m_aDelivered.Count() == m_aPeers.Count() || GetGame().GetWorld().GetWorldTime() >= m_fDeliveryDeadlineMs))
			{
				foreach (int peer : m_aPeers)
					if (!m_aDelivered.Contains(peer)) RecordHost(m_sCheckpoint + "_delivery_peer_" + peer, false, "initial_actor_delivery_timeout");
				if (m_aDelivered.Count() != m_aPeers.Count())
					PrintFormat("MP_VALIDATION suite=%1 event=initial_delivery revision=%2 delivered=%3 required=%4",
						ValidationSuite(), m_iRevision, m_aDelivered.Count(), m_aPeers.Count(), level: LogLevel.ERROR);
				m_bInitialDelivery = false;
				m_fWait = 0;
				Replication.BumpMe();
			}
		}
		if (m_bCheckpointReady && !m_bInitialDelivery && m_iRevision > 0 && m_iLocalRevision != -m_iRevision)
		{
			if (m_iLocalRevision != m_iRevision)
			{
				m_iLocalRevision = m_iRevision; m_fLocalWait = 0; m_fMatched = -1;
			}
			m_fLocalWait += elapsed;
			string reason;
			bool matches = Matches(reason, true);
			if (matches)
			{
				if (m_fMatched < 0) m_fMatched = 0;
				else m_fMatched += elapsed;
			}
			else m_fMatched = -1;
			bool passed = matches && m_fMatched >= 0.3;
			// A match at the convergence deadline still needs its full stable interval.
			// Any mismatch after that deadline fails immediately; the host remains bounded.
			if (player && (passed || (!matches && m_fLocalWait >= 8)))
			{
				m_iLocalRevision = -m_iRevision;
				m_iObservations++;
				if (!passed && reason.StartsWith("actor_count ")) ReportCensusMismatch();
				if (!passed)
					PrintFormat("MP_VALIDATION suite=%1 event=observation revision=%2 check=%3 result=FAIL reason=%4 wait=%5 stable=%6",
						ValidationSuite(), m_iRevision, m_sCheckpoint, reason, m_fLocalWait, m_fMatched, level: LogLevel.ERROR);
				if (Replication.IsServer()) ReceiveObservation(m_iRevision, player.GetPlayerId(), passed, reason);
				else player.MP_ReportPeerValidation(m_iRevision, passed, reason);
			}
		}
		if (Replication.IsServer() && m_bWaiting && m_bCheckpointReady && !m_bInitialDelivery
			&& (m_aReported.Count() == m_aPeers.Count() || m_fWait >= 10))
		{
			foreach (int peer : m_aPeers)
				if (!m_aReported.Contains(peer)) RecordHost(m_sCheckpoint + "_peer_" + peer, false, "missing_observation_timeout");
			m_bWaiting = false;
			m_iCheckpoints++;
			m_aPrevious.Copy(m_aIds);
			OnPeerCheckpointFinished();
		}
	}

	protected void FinishPeerValidation()
	{
		if (m_bComplete) return;
		RecordHost("connected_peer_coverage", m_aPeers.Count() >= 2 && m_iCheckpoints > 0);
		m_bComplete = true;
		Replication.BumpMe();
		ReportCompletion();
	}

	protected void ReportCompletion()
	{
		m_bReportedCompletion = true;
		string peer = "client"; if (Replication.IsServer()) peer = "host";
		int failed = m_iFailed;
		if (!m_iObservations) failed++;
		string result = "PASS"; if (failed > 0) result = "FAIL";
		int checks = m_iObservations;
		if (Replication.IsServer()) checks = m_iPassed + m_iFailed;
		PrintFormat("MP_VALIDATION suite=%1 peer=%2 event=complete result=%3 checks=%4 observations=%5 failed=%6", ValidationSuite(), peer, result, checks, m_iObservations, failed);
	}
}

modded class SCR_PlayerController
{
	void MP_ReportPeerValidation(int revision, bool passed, string reason, bool initialDelivery = false)
	{
		Rpc(RpcAsk_MPReportPeerValidation, revision, passed, reason, initialDelivery);
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Server)]
	protected void RpcAsk_MPReportPeerValidation(int revision, bool passed, string reason, bool initialDelivery)
	{
		if (MP_PeerValidationComponent.Active)
			MP_PeerValidationComponent.Active.ReceiveObservation(revision, GetPlayerId(), passed, reason, initialDelivery);
	}
}
