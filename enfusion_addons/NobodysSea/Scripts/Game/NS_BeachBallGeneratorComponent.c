// The authority spawns the balls; each ball replicates itself.
[ComponentEditorProps(category: "GameScripted/Nobody's Sea", description: "Launches beach balls like a particle emitter")]
class NS_BeachBallGeneratorComponentClass : ScriptComponentClass {}

class NS_BeachBallGeneratorComponent : ScriptComponent
{
	static const ResourceName BALL_PREFAB = "{0C634E5F72573561}Prefabs/Props/NS_GeneratedBeachBall.et";

	[Attribute("8", UIWidgets.EditBox, "Launch speed in m/s.", category: "Generator")]
	protected float m_fVelocity;

	[Attribute("2", UIWidgets.EditBox, "Each ball's launch speed varies at random by up to this many m/s either way.", category: "Generator")]
	protected float m_fVelocityRnd;

	[Attribute("0", UIWidgets.EditBox, "Launch direction in degrees right of the generator's forward axis.", category: "Generator")]
	protected float m_fDirectionYaw;

	[Attribute("45", UIWidgets.EditBox, "Launch direction in degrees above the generator's horizontal plane.", category: "Generator")]
	protected float m_fDirectionPitch;

	[Attribute("10", UIWidgets.EditBox, "Each ball leaves up to this many degrees off the launch direction, at random.", category: "Generator")]
	protected float m_fDirectionRnd;

	[Attribute("2", UIWidgets.EditBox, "Balls launched per second.", category: "Generator")]
	protected float m_fBirthRate;

	[Attribute("0.5", UIWidgets.EditBox, "The rate before each ball varies at random by up to this many balls per second either way.", category: "Generator")]
	protected float m_fBirthRateRnd;

	[Attribute("0", UIWidgets.EditBox, "Seconds after the generator loads that the first ball leaves.", category: "Generator")]
	protected float m_fStartTime;

	[Attribute("10", UIWidgets.EditBox, "Seconds after the generator loads that it stops launching.", category: "Generator")]
	protected float m_fFinishTime;

	protected ref RandomGenerator m_Random = new RandomGenerator();
	protected ref Resource m_Ball;
	protected float m_fTime;
	protected float m_fNextBirth;
	protected bool m_bGarbageChecked;

	static string SettingsProblem(BaseContainer source)
	{
		if (!source) return "component settings unavailable";
		float velocity, velocityRnd, directionRnd, birthRate, birthRateRnd;
		float startTime, finishTime;
		source.Get("m_fVelocity", velocity);
		source.Get("m_fVelocityRnd", velocityRnd);
		source.Get("m_fDirectionRnd", directionRnd);
		source.Get("m_fBirthRate", birthRate);
		source.Get("m_fBirthRateRnd", birthRateRnd);
		source.Get("m_fStartTime", startTime);
		source.Get("m_fFinishTime", finishTime);
		if (velocity < 0 || velocityRnd < 0 || velocityRnd > velocity)
			return "Velocity must not be negative, and Velocity Rnd must be 0 to Velocity";
		if (directionRnd < 0 || directionRnd > 180)
			return "Direction Rnd must be 0-180";
		if (birthRate <= 0 || birthRateRnd < 0 || birthRateRnd >= birthRate)
			return "Birth Rate must be positive, and Birth Rate Rnd must be 0 or more and below Birth Rate";
		if (startTime < 0 || finishTime <= startTime)
			return "Start Time must not be negative, and Finish Time must be after it";
		return string.Empty;
	}

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_Global.IsEditMode())
			return;
		string problem = SettingsProblem(GetComponentSource(owner));
		if (!problem.IsEmpty())
		{
			Print(string.Format("NS_BEACH_BALL_GENERATOR invalid on '%1': %2", owner.GetName(), problem), LogLevel.ERROR);
			return;
		}
		if (Replication.IsClient())
			return;
		m_Ball = Resource.Load(BALL_PREFAB);
		if (!m_Ball || !m_Ball.IsValid() || !SCR_BaseContainerTools.FindComponentSource(m_Ball, NS_BeachBallComponent))
		{
			Print("NS_BEACH_BALL_GENERATOR needs its beach ball prefab " + BALL_PREFAB, LogLevel.ERROR);
			return;
		}
		m_fNextBirth = m_fStartTime;
		SetEventMask(owner, EntityEvent.FRAME);
		owner.SetFlags(EntityFlags.ACTIVE);
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		m_fTime += timeSlice;
		while (m_fNextBirth <= m_fTime && m_fNextBirth < m_fFinishTime)
		{
			if (!Launch(owner, m_fTime - m_fNextBirth))
			{
				ClearEventMask(owner, EntityEvent.FRAME);
				return;
			}
			m_fNextBirth += 1 / m_Random.RandFloatXY(m_fBirthRate - m_fBirthRateRnd, m_fBirthRate + m_fBirthRateRnd);
		}
		if (m_fNextBirth >= m_fFinishTime)
			ClearEventMask(owner, EntityEvent.FRAME);
	}

	// A ball born earlier in the frame starts as far along its path as it would have flown since.
	protected bool Launch(IEntity owner, float age)
	{
		float yaw = m_fDirectionYaw * Math.DEG2RAD;
		float pitch = m_fDirectionPitch * Math.DEG2RAD;
		vector forward = Vector(Math.Sin(yaw) * Math.Cos(pitch), Math.Sin(pitch), Math.Cos(yaw) * Math.Cos(pitch));
		vector right = Vector(Math.Cos(yaw), 0, -Math.Sin(yaw));
		vector up = Vector(-Math.Sin(yaw) * Math.Sin(pitch), Math.Cos(pitch), -Math.Cos(yaw) * Math.Sin(pitch));
		// Uniform over the cone's solid angle.
		float spread = Math.Acos(1 - m_Random.RandFloat01() * (1 - Math.Cos(m_fDirectionRnd * Math.DEG2RAD)));
		float around = m_Random.RandFloatXY(0, Math.PI2);
		vector direction = forward * Math.Cos(spread) + (right * Math.Cos(around) + up * Math.Sin(around)) * Math.Sin(spread);

		vector transform[4];
		owner.GetWorldTransform(transform);
		vector velocity = direction.Multiply3(transform).Normalized() * m_Random.RandFloatXY(m_fVelocity - m_fVelocityRnd, m_fVelocity + m_fVelocityRnd);
		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		Math3D.MatrixIdentity4(params.Transform);
		params.Transform[3] = transform[3] + velocity * age;
		IEntity ball = GetGame().SpawnEntityPrefab(m_Ball, owner.GetWorld(), params);
		if (!ball)
		{
			Print(string.Format("NS_BEACH_BALL_GENERATOR stopped on '%1': cannot spawn %2", owner.GetName(), BALL_PREFAB), LogLevel.ERROR);
			return false;
		}
		Physics body = ball.GetPhysics();
		if (body)
			body.SetVelocity(velocity);
		SCR_GarbageSystem garbage = SCR_GarbageSystem.GetByEntityWorld(ball);
		if (garbage)
			garbage.Insert(ball);
		if (!m_bGarbageChecked)
		{
			m_bGarbageChecked = true;
			// The garbage system drops an entity that matches none of its rules after about 5 s.
			GetGame().GetCallqueue().CallLater(CheckGarbage, 10000, false, ball);
		}
		return true;
	}

	protected void CheckGarbage(IEntity ball)
	{
		SCR_GarbageSystem garbage = SCR_GarbageSystem.GetByEntityWorld(GetOwner());
		if (ball && (!garbage || !garbage.IsInserted(ball)))
			Print(string.Format("NS_BEACH_BALL_GENERATOR on '%1': this world's garbage system does not track beach balls, so they stay until deleted", GetOwner().GetName()), LogLevel.WARNING);
	}

	override void OnDelete(IEntity owner)
	{
		if (GetGame())
			GetGame().GetCallqueue().Remove(CheckGarbage);
		super.OnDelete(owner);
	}
}
