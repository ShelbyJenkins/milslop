// Duct Reforger Connector
//
// Game-side half of the loopback HTTP data channel. The endpoint is always
// 127.0.0.1 and only its port comes from -ductConnectorPort. Add-ons register
// DTC_ConnectorHandler methods the sidecar can call and send named messages
// to the sidecar with DTC_Connector.Send. Records are assembled as JSON text
// so handler results and message params pass through unchanged.

//! One method the sidecar can call. Subclass it and pass an instance to DTC_Connector.Register.
class DTC_ConnectorHandler
{
	//! Namespaced method name: segments of letters, digits, '_' and '-' joined by dots, such as "myaddon.status".
	string GetMethod()
	{
		return string.Empty;
	}

	//! Positive version of the params and result shapes. Requests whose params carry another schema_version are refused.
	int GetSchemaVersion()
	{
		return 0;
	}

	//! Runs on the game update path with the request's params object. Return true with a JSON object in resultJson, or false with a message in error.
	bool Execute(string paramsJson, out string resultJson, out string error)
	{
		error = "connector handler is not implemented";
		return false;
	}
}

//! Liveness method: echoes a challenge with the connector role and the update tick it ran on.
class DTC_PingHandler : DTC_ConnectorHandler
{
	protected string m_Role;

	void DTC_PingHandler(string role)
	{
		m_Role = role;
	}

	override string GetMethod()
	{
		return "connector.ping";
	}

	override int GetSchemaVersion()
	{
		return 1;
	}

	override bool Execute(string paramsJson, out string resultJson, out string error)
	{
		error = "invalid connector.ping params";
		array<string> keys = {"schema_version", "challenge"};
		JsonLoadContext reader = new JsonLoadContext();
		string challenge;
		if (!DTC_JsonShape.HasExactKeys(paramsJson, 1, keys) || !reader.LoadFromString(paramsJson) || !reader.ReadValue("challenge", challenge) || !DTC_Connector.IsToken(challenge, 64))
			return false;

		error = "could not encode the connector.ping result";
		JsonSaveContext writer = new JsonSaveContext();
		bool valid = writer.WriteValue("schema_version", 1);
		valid = writer.WriteValue("challenge", challenge) && valid;
		valid = writer.WriteValue("role", m_Role) && valid;
		valid = writer.WriteValue("update_tick", System.GetTickCount()) && valid;
		resultJson = writer.SaveToString();
		return valid;
	}
}

//! Structural checks for sidecar records and for the JSON text the connector splices into its own.
class DTC_JsonShape
{
	//! Collects the keys of the objects nested depth brackets deep. Fails unless json is one object with matched brackets and closed strings.
	static bool CollectKeys(string json, int depth, notnull array<string> keys, notnull array<int> colons)
	{
		keys.Clear();
		colons.Clear();
		string open;
		bool inString;
		bool escaped;
		bool closed;
		int stringStart;
		int stringEnd;
		int length = json.Length();
		for (int index = 0; index < length; index++)
		{
			string character = json.Get(index);
			if (inString)
			{
				if (escaped)
				{
					escaped = false;
				}
				else if (character == "\\")
				{
					escaped = true;
				}
				else if (character == "\"")
				{
					inString = false;
					stringEnd = index;
				}
				continue;
			}
			if (character == " " || character == "\t" || character == "\r" || character == "\n")
				continue;
			if (closed || (open.IsEmpty() && character != "{"))
				return false;

			if (character == "\"")
			{
				inString = true;
				stringStart = index + 1;
			}
			else if (character == "{" || character == "[")
			{
				open += character;
			}
			else if (character == "}" || character == "]")
			{
				int top = open.Length() - 1;
				if ((character == "}") != (open.Get(top) == "{"))
					return false;
				open = open.Substring(0, top);
				closed = open.IsEmpty();
			}
			else if (character == ":" && open.Length() == depth)
			{
				keys.Insert(json.Substring(stringStart, stringEnd - stringStart));
				colons.Insert(index);
			}
		}
		return closed;
	}

	//! Whether keys holds exactly the expected keys, each once.
	static bool IsKeySet(notnull array<string> keys, notnull array<string> expected)
	{
		if (keys.Count() != expected.Count())
			return false;
		foreach (string key : expected)
		{
			if (keys.Find(key) == -1)
				return false;
		}
		return true;
	}

	static bool HasExactKeys(string json, int depth, notnull array<string> expected)
	{
		array<string> keys = {};
		array<int> colons = {};
		return CollectKeys(json, depth, keys, colons) && IsKeySet(keys, expected);
	}

	//! Whether json is one well-formed object.
	static bool IsObject(string json)
	{
		array<string> keys = {};
		array<int> colons = {};
		JsonLoadContext context = new JsonLoadContext();
		return CollectKeys(json, 1, keys, colons) && context.LoadFromString(json);
	}

	//! Whether json is one well-formed object whose root schema_version is a positive integer literal, which it reads.
	static bool ReadSchemaVersion(string json, out int schemaVersion)
	{
		array<string> keys = {};
		array<int> colons = {};
		JsonLoadContext context = new JsonLoadContext();
		if (!CollectKeys(json, 1, keys, colons) || !context.LoadFromString(json))
			return false;

		int start = -1;
		for (int index = 0; index < keys.Count(); index++)
		{
			if (keys[index] != "schema_version")
				continue;
			if (start != -1)
				return false;
			start = SkipSpace(json, colons[index] + 1);
		}
		if (start == -1)
			return false;

		int end = start;
		while ("0123456789".IndexOf(json.Get(end)) != -1)
			end++;
		string literal = json.Substring(start, end - start);
		schemaVersion = literal.ToInt();
		return schemaVersion >= 1 && schemaVersion.ToString() == literal && ",} \t\r\n".IndexOf(json.Get(end)) != -1;
	}

	//! Splits the array that opens at the first non-space character from start into its object elements.
	static bool ExtractObjectArray(string json, int start, notnull array<string> objects)
	{
		objects.Clear();
		int length = json.Length();
		int index = SkipSpace(json, start);
		if (index >= length || json.Get(index) != "[")
			return false;
		index = SkipSpace(json, index + 1);
		if (index < length && json.Get(index) == "]")
			return true;

		while (index < length && json.Get(index) == "{")
		{
			int end = FindClose(json, index);
			if (end == -1)
				return false;
			objects.Insert(json.Substring(index, end - index + 1));
			index = SkipSpace(json, end + 1);
			if (index >= length)
				return false;
			if (json.Get(index) == "]")
				return true;
			if (json.Get(index) != ",")
				return false;
			index = SkipSpace(json, index + 1);
		}
		return false;
	}

	//! Returns the index of the bracket closing the object or array that opens at start, or -1.
	static int FindClose(string json, int start)
	{
		bool inString;
		bool escaped;
		int nesting;
		int length = json.Length();
		for (int index = start; index < length; index++)
		{
			string character = json.Get(index);
			if (inString)
			{
				if (escaped)
					escaped = false;
				else if (character == "\\")
					escaped = true;
				else if (character == "\"")
					inString = false;
				continue;
			}
			if (character == "\"")
			{
				inString = true;
			}
			else if (character == "{" || character == "[")
			{
				nesting++;
			}
			else if (character == "}" || character == "]")
			{
				nesting--;
				if (nesting == 0)
					return index;
			}
		}
		return -1;
	}

	static int SkipSpace(string json, int index)
	{
		int length = json.Length();
		while (index < length && " \t\r\n".IndexOf(json.Get(index)) != -1)
			index++;
		return index;
	}
}

class DTC_HostRecord
{
	int m_Sequence;
	string m_RequestId;
	string m_Method;
	int m_SchemaVersion;
	string m_Params;
	string m_Raw;
}

class DTC_PendingCommand
{
	string m_RequestId;
	string m_Params;
	ref DTC_ConnectorHandler m_Handler;
}

class DTC_CachedResponse
{
	string m_RequestId;
	string m_Rpc;
}

class DTC_OutboundRecord
{
	int m_Sequence;
	string m_Json;
}

class DTC_Connector
{
	protected const int PROTOCOL_VERSION = 1;
	protected const int ADDON_VERSION = 1;
	protected const int REQUEST_REGISTER = 1;
	protected const int REQUEST_EXCHANGE = 2;
	protected const int RETRY_INTERVAL_MS = 250;
	protected const int MAX_BODY_BYTES = 262144;
	protected const int MAX_RECORD_BYTES = 65536;
	protected const int MAX_BATCH_RECORDS = 64;
	protected const int COMMAND_CAPACITY = 16;
	protected const int OUTBOUND_CAPACITY = 64;
	protected const int RECENT_CAPACITY = 32;
	protected const int MAX_INTEGER = 2147483647;
	protected const string TOKEN_ALPHABET = "abcdefghijklmnopqrstuvwxyz0123456789-_";
	protected const string METHOD_ALPHABET = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";

	protected static ref DTC_Connector s_Instance;

	protected ref map<string, ref DTC_ConnectorHandler> m_Handlers = new map<string, ref DTC_ConnectorHandler>();
	protected int m_HandlersRevision;
	protected int m_AdvertisedRevision;
	protected string m_Role;
	protected string m_GameInstanceNonce;
	protected string m_RegistrationNonce;
	protected string m_ConnectorId;
	protected string m_SessionId;
	protected string m_SessionToken;
	protected int m_BodyLimit = MAX_BODY_BYTES;
	protected int m_RecordLimit = MAX_RECORD_BYTES;
	protected int m_BatchLimit = 8;
	protected int m_HighestHostSequence;
	protected int m_HighestGameAck;
	protected int m_NextGameSequence = 1;
	protected int m_LastSentGameSequence;
	protected int m_RequestKind;
	protected bool m_Running;
	protected bool m_Online;
	protected bool m_InFlight;
	protected bool m_DrainScheduled;
	protected bool m_RetryReported;
	protected RestContext m_RestContext;
	protected ref RestCallback m_Callback;
	protected ref DTC_PendingCommand m_Executing;
	protected ref array<ref DTC_PendingCommand> m_Commands = {};
	protected ref array<ref DTC_OutboundRecord> m_Outbound = {};
	protected ref array<ref DTC_CachedResponse> m_Recent = {};
	protected ref array<ref DTC_HostRecord> m_RecentHostRecords = {};

	//! Makes handler callable by the sidecar, replacing any handler with the same method. Returns false for an invalid method or schema version.
	static bool Register(notnull DTC_ConnectorHandler handler)
	{
		return GetInstance().AddHandler(handler);
	}

	//! Queues a message for the sidecar. paramsJson must be a JSON object with a positive integer schema_version. Returns false while no session is active, when the queue is full, or for an invalid message.
	static bool Send(string method, string paramsJson)
	{
		return GetInstance().QueueMessage(method, paramsJson);
	}

	//! Connects to the sidecar named by -ductConnectorPort.
	static void Start(string role)
	{
		GetInstance().Connect(role);
	}

	static bool IsToken(string value, int maximumLength)
	{
		int length = value.Length();
		if (length < 1 || length > maximumLength)
			return false;
		for (int index = 0; index < length; index++)
		{
			if (TOKEN_ALPHABET.IndexOf(value.Get(index)) == -1)
				return false;
		}
		return true;
	}

	static bool IsMethodName(string method)
	{
		int segments = 1;
		int segmentLength;
		int length = method.Length();
		for (int index = 0; index < length; index++)
		{
			string character = method.Get(index);
			if (character == ".")
			{
				if (segmentLength == 0)
					return false;
				segments++;
				segmentLength = 0;
			}
			else if (METHOD_ALPHABET.IndexOf(character) == -1)
			{
				return false;
			}
			else
			{
				segmentLength++;
			}
		}
		return segments > 1 && segmentLength > 0;
	}

	protected static DTC_Connector GetInstance()
	{
		if (!s_Instance)
			s_Instance = new DTC_Connector();
		return s_Instance;
	}

	protected bool AddHandler(DTC_ConnectorHandler handler)
	{
		string method = handler.GetMethod();
		int schemaVersion = handler.GetSchemaVersion();
		if (!IsMethodName(method) || schemaVersion < 1)
		{
			Print(string.Format("DTC_CONNECTOR refused handler: invalid method %1 or schema version %2", method, schemaVersion), LogLevel.ERROR);
			return false;
		}

		DTC_ConnectorHandler previous = m_Handlers.Get(method);
		m_Handlers.Set(method, handler);
		if (previous && previous.GetSchemaVersion() == schemaVersion)
			return true;
		m_HandlersRevision++;
		if (m_Online)
			EndSession("connector methods changed");
		return true;
	}

	protected bool QueueMessage(string method, string paramsJson)
	{
		if (!m_Online || QueuedRecords() >= OUTBOUND_CAPACITY)
			return false;

		int schemaVersion;
		string rpc;
		if (!IsMethodName(method) || paramsJson.Length() > m_RecordLimit || !DTC_JsonShape.ReadSchemaVersion(paramsJson, schemaVersion) || !BuildMessage(method, paramsJson, rpc) || RecordJson(m_NextGameSequence, rpc).Length() > m_RecordLimit)
		{
			Print(string.Format("DTC_CONNECTOR refused message %1: it needs a namespaced method and a JSON object with a positive integer schema_version that fits one record", method), LogLevel.ERROR);
			return false;
		}
		AppendOutbound(rpc);
		return m_Online;
	}

	protected void Connect(string role)
	{
		if (m_Running)
			return;

		string portText;
		if (!System.GetCLIParam("ductConnectorPort", portText))
		{
			Print("DTC_CONNECTOR offline: -ductConnectorPort was not supplied", LogLevel.NORMAL);
			return;
		}
		int port;
		if (!ParsePort(portText, port))
		{
			Print("DTC_CONNECTOR refused invalid -ductConnectorPort", LogLevel.ERROR);
			return;
		}

		RestApi restApi = GetGame().GetRestApi();
		if (!restApi)
		{
			Print("DTC_CONNECTOR could not obtain the engine REST API", LogLevel.ERROR);
			return;
		}
		m_RestContext = restApi.GetContext(string.Format("http://127.0.0.1:%1/", port));
		if (!m_RestContext || !m_RestContext.SetHeaders("Content-Type,application/json,Accept,application/json"))
		{
			Print("DTC_CONNECTOR could not create the loopback REST context; -noBackend disables the engine REST API", LogLevel.ERROR);
			return;
		}
		m_RestContext.SetTimeout(5);

		m_Role = role;
		m_GameInstanceNonce = GenerateToken("g");
		m_RegistrationNonce = GenerateToken("r");
		if (!IsToken(m_GameInstanceNonce, 96) || !IsToken(m_RegistrationNonce, 96))
		{
			Print("DTC_CONNECTOR generated an invalid registration nonce", LogLevel.ERROR);
			return;
		}

		AddHandler(new DTC_PingHandler(role));
		m_Running = true;
		Print(string.Format("DTC_CONNECTOR instance_ready role=%1 nonce=%2", m_Role, m_GameInstanceNonce), LogLevel.NORMAL);
		// Registration waits a frame so handlers registered during game start are advertised.
		GetGame().GetCallqueue().CallLater(BeginRegistration, 0, false);
	}

	protected void BeginRegistration()
	{
		if (!m_Running || m_Online || m_InFlight)
			return;

		JsonSaveContext context = new JsonSaveContext();
		bool valid = context.WriteValue("protocol_version", PROTOCOL_VERSION);
		valid = context.WriteValue("registration_nonce", m_RegistrationNonce) && valid;
		valid = context.WriteValue("game_instance_nonce", m_GameInstanceNonce) && valid;
		valid = context.WriteValue("role", m_Role) && valid;
		valid = context.WriteValue("addon_version", ADDON_VERSION) && valid;
		valid = context.StartObject("capabilities") && valid;
		foreach (string method, DTC_ConnectorHandler handler : m_Handlers)
		{
			valid = context.WriteValue(method, handler.GetSchemaVersion()) && valid;
		}
		valid = context.EndObject() && valid;
		string body = context.SaveToString();
		if (!valid || body.Length() > MAX_BODY_BYTES)
		{
			Print("DTC_CONNECTOR stopped: could not encode registration", LogLevel.ERROR);
			m_Running = false;
			return;
		}

		m_AdvertisedRevision = m_HandlersRevision;
		StartRequest(REQUEST_REGISTER);
		m_RestContext.POST(m_Callback, "v1/connectors/register", body);
	}

	protected void BeginExchange()
	{
		if (!m_Running || !m_Online || m_InFlight)
			return;

		string body;
		int lastSent;
		if (!BuildExchange(body, lastSent))
		{
			EndSession("could not encode a bounded exchange");
			return;
		}
		m_LastSentGameSequence = lastSent;
		StartRequest(REQUEST_EXCHANGE);
		m_RestContext.POST(m_Callback, "v1/connectors/exchange", body);
	}

	protected void StartRequest(int requestKind)
	{
		m_Callback = new RestCallback();
		m_Callback.SetOnSuccess(OnRestSuccess);
		m_Callback.SetOnError(OnRestError);
		m_RequestKind = requestKind;
		m_InFlight = true;
	}

	protected void OnRestSuccess(RestCallback callback = null)
	{
		if (!m_Running || !callback || callback != m_Callback)
			return;
		int requestKind = m_RequestKind;
		m_InFlight = false;
		m_RequestKind = 0;
		m_Callback = null;

		if (requestKind == REQUEST_REGISTER)
			HandleRegistration(callback.GetData());
		else if (requestKind == REQUEST_EXCHANGE)
			HandleExchange(callback.GetData());
	}

	protected void OnRestError(RestCallback callback = null)
	{
		if (!m_Running || !callback || callback != m_Callback)
			return;
		int requestKind = m_RequestKind;
		int httpCode = callback.GetHttpCode();
		m_InFlight = false;
		m_RequestKind = 0;
		m_Callback = null;

		// Resending a refused body cannot succeed; only backpressure and transport failures are retried.
		bool refused = httpCode >= 400 && httpCode < 500 && httpCode != 429;
		if (requestKind == REQUEST_REGISTER)
		{
			if (refused)
			{
				Print(string.Format("DTC_CONNECTOR stopped: sidecar refused registration with HTTP %1", httpCode), LogLevel.ERROR);
				m_Running = false;
				return;
			}
			ReportRetry("registration", httpCode);
			ScheduleRegistrationRetry();
			return;
		}
		if (refused)
		{
			EndSession(string.Format("sidecar refused exchange with HTTP %1", httpCode));
			return;
		}
		ReportRetry("exchange", httpCode);
		ScheduleExchangeRetry();
	}

	protected void ReportRetry(string request, int httpCode)
	{
		if (m_RetryReported)
			return;
		m_RetryReported = true;
		Print(string.Format("DTC_CONNECTOR %1 failed with HTTP %2; retrying", request, httpCode), LogLevel.WARNING);
	}

	protected void HandleRegistration(string encoded)
	{
		array<string> keys = {
			"protocol_version", "connector_id", "session_id", "session_token",
			"poll_interval_ms", "maximum_body_bytes", "maximum_record_bytes",
			"maximum_batch_records"
		};
		if (m_AdvertisedRevision != m_HandlersRevision)
		{
			ScheduleRegistrationRetry();
			return;
		}
		if (encoded.Length() < 1 || encoded.Length() > MAX_BODY_BYTES || !DTC_JsonShape.HasExactKeys(encoded, 1, keys))
		{
			ScheduleRegistrationRetry();
			return;
		}

		JsonLoadContext context = new JsonLoadContext();
		if (!context.LoadFromString(encoded))
		{
			ScheduleRegistrationRetry();
			return;
		}
		int protocolVersion;
		string connectorId;
		string sessionId;
		string sessionToken;
		int pollIntervalMs;
		int bodyLimit;
		int recordLimit;
		int batchLimit;
		bool valid = context.ReadValue("protocol_version", protocolVersion);
		valid = context.ReadValue("connector_id", connectorId) && valid;
		valid = context.ReadValue("session_id", sessionId) && valid;
		valid = context.ReadValue("session_token", sessionToken) && valid;
		valid = context.ReadValue("poll_interval_ms", pollIntervalMs) && valid;
		valid = context.ReadValue("maximum_body_bytes", bodyLimit) && valid;
		valid = context.ReadValue("maximum_record_bytes", recordLimit) && valid;
		valid = context.ReadValue("maximum_batch_records", batchLimit) && valid;
		if (!valid || protocolVersion != PROTOCOL_VERSION)
		{
			ScheduleRegistrationRetry();
			return;
		}
		if (!IsToken(connectorId, 96) || !IsToken(sessionId, 64) || !IsToken(sessionToken, 96))
		{
			ScheduleRegistrationRetry();
			return;
		}
		if (pollIntervalMs < 10 || pollIntervalMs > 60000)
		{
			ScheduleRegistrationRetry();
			return;
		}
		if (bodyLimit < 4096 || bodyLimit > MAX_BODY_BYTES || recordLimit < 1 || recordLimit > MAX_RECORD_BYTES || recordLimit > bodyLimit)
		{
			ScheduleRegistrationRetry();
			return;
		}
		if (batchLimit < 1 || batchLimit > MAX_BATCH_RECORDS)
		{
			ScheduleRegistrationRetry();
			return;
		}

		m_ConnectorId = connectorId;
		m_SessionId = sessionId;
		m_SessionToken = sessionToken;
		m_BodyLimit = bodyLimit;
		m_RecordLimit = recordLimit;
		m_BatchLimit = batchLimit;
		m_HighestHostSequence = 0;
		m_HighestGameAck = 0;
		m_NextGameSequence = 1;
		m_LastSentGameSequence = 0;
		m_Executing = null;
		m_Commands.Clear();
		m_Outbound.Clear();
		m_Recent.Clear();
		m_RecentHostRecords.Clear();
		m_Online = true;
		m_RetryReported = false;
		Print(string.Format("DTC_CONNECTOR session_ready session=%1", m_SessionId), LogLevel.NORMAL);
		ScheduleExchange(1);
	}

	protected void HandleExchange(string encoded)
	{
		if (!m_Online)
			return;
		array<string> expected = {
			"protocol_version", "session_id", "highest_game_sequence_admitted",
			"host_records", "next_poll_delay_ms"
		};
		array<string> keys = {};
		array<int> colons = {};
		if (encoded.Length() > m_BodyLimit || !DTC_JsonShape.CollectKeys(encoded, 1, keys, colons) || !DTC_JsonShape.IsKeySet(keys, expected))
		{
			EndSession("exchange response failed root validation");
			return;
		}

		array<string> rawRecords = {};
		if (!DTC_JsonShape.ExtractObjectArray(encoded, colons[keys.Find("host_records")] + 1, rawRecords) || rawRecords.Count() > m_BatchLimit)
		{
			EndSession("exchange response carried an invalid host_records array");
			return;
		}

		JsonLoadContext context = new JsonLoadContext();
		if (!context.LoadFromString(encoded))
		{
			EndSession("exchange response was not JSON");
			return;
		}
		int protocolVersion;
		string sessionId;
		int gameAck;
		int nextDelay;
		bool valid = context.ReadValue("protocol_version", protocolVersion);
		valid = context.ReadValue("session_id", sessionId) && valid;
		valid = context.ReadValue("highest_game_sequence_admitted", gameAck) && valid;
		valid = context.ReadValue("next_poll_delay_ms", nextDelay) && valid;
		if (!valid || protocolVersion != PROTOCOL_VERSION || sessionId != m_SessionId)
		{
			EndSession("exchange response named the wrong protocol or session");
			return;
		}
		if (gameAck < m_HighestGameAck || gameAck > m_LastSentGameSequence || nextDelay < 10 || nextDelay > 60000)
		{
			EndSession("exchange response carried an invalid acknowledgement or delay");
			return;
		}

		array<ref DTC_HostRecord> newRecords = {};
		int trialHighest = m_HighestHostSequence;
		foreach (string raw : rawRecords)
		{
			if (raw.Length() > m_RecordLimit)
			{
				EndSession("host record exceeded the negotiated limit");
				return;
			}
			DTC_HostRecord record;
			if (!ParseHostRecord(raw, record))
			{
				EndSession("host record failed protocol validation");
				return;
			}
			if (record.m_Sequence <= m_HighestHostSequence)
			{
				DTC_HostRecord duplicate = FindRecentHostRecord(record.m_Sequence);
				if (!duplicate || duplicate.m_Raw != record.m_Raw)
				{
					EndSession("retransmitted host sequence changed or expired");
					return;
				}
				continue;
			}
			if (trialHighest == MAX_INTEGER || record.m_Sequence != trialHighest + 1)
			{
				EndSession("host sequence skipped or exhausted");
				return;
			}
			trialHighest = record.m_Sequence;
			newRecords.Insert(record);
		}

		m_RetryReported = false;
		RemoveAcknowledged(gameAck);
		// Each admitted record adds at most one queued record, so every admitted request keeps room for its response.
		if (QueuedRecords() + newRecords.Count() <= OUTBOUND_CAPACITY)
		{
			foreach (DTC_HostRecord record : newRecords)
			{
				m_HighestHostSequence = record.m_Sequence;
				RememberHostRecord(record);
				AdmitHostRecord(record);
				if (!m_Online)
					return;
			}
		}
		ScheduleExchange(nextDelay);
	}

	protected bool ParseHostRecord(string raw, out DTC_HostRecord record)
	{
		array<string> outerKeys = {"protocol_version", "session_id", "sequence", "rpc"};
		array<string> rpcKeys = {"jsonrpc", "id", "method", "params"};
		array<string> keys = {};
		array<int> colons = {};
		if (!DTC_JsonShape.HasExactKeys(raw, 1, outerKeys) || !DTC_JsonShape.CollectKeys(raw, 2, keys, colons) || !DTC_JsonShape.IsKeySet(keys, rpcKeys))
			return false;
		int paramsStart = DTC_JsonShape.SkipSpace(raw, colons[keys.Find("params")] + 1);
		if (paramsStart >= raw.Length() || raw.Get(paramsStart) != "{")
			return false;
		int paramsEnd = DTC_JsonShape.FindClose(raw, paramsStart);
		if (paramsEnd == -1)
			return false;
		string paramsJson = raw.Substring(paramsStart, paramsEnd - paramsStart + 1);
		int schemaVersion;
		if (!DTC_JsonShape.ReadSchemaVersion(paramsJson, schemaVersion))
			return false;

		JsonLoadContext context = new JsonLoadContext();
		if (!context.LoadFromString(raw))
			return false;
		int protocolVersion;
		string sessionId;
		int sequence;
		if (!context.ReadValue("protocol_version", protocolVersion) || !context.ReadValue("session_id", sessionId) || !context.ReadValue("sequence", sequence))
			return false;
		if (protocolVersion != PROTOCOL_VERSION || sessionId != m_SessionId || sequence < 1)
			return false;
		if (!context.StartObject("rpc"))
			return false;
		string jsonRpc;
		string requestId;
		string method;
		if (!context.ReadValue("jsonrpc", jsonRpc) || !context.ReadValue("id", requestId) || !context.ReadValue("method", method))
			return false;
		context.EndObject();
		if (jsonRpc != "2.0" || requestId.IsEmpty() || method.IsEmpty())
			return false;

		record = new DTC_HostRecord();
		record.m_Sequence = sequence;
		record.m_RequestId = requestId;
		record.m_Method = method;
		record.m_SchemaVersion = schemaVersion;
		record.m_Params = paramsJson;
		record.m_Raw = raw;
		return true;
	}

	protected void AdmitHostRecord(DTC_HostRecord record)
	{
		DTC_CachedResponse cached = FindRecent(record.m_RequestId);
		if (cached)
		{
			AppendOutbound(cached.m_Rpc);
			return;
		}
		if (IsPending(record.m_RequestId))
			return;

		DTC_ConnectorHandler handler = m_Handlers.Get(record.m_Method);
		if (!handler)
		{
			Fail(record.m_RequestId, -32601, "unknown connector method");
			return;
		}
		if (record.m_SchemaVersion != handler.GetSchemaVersion())
		{
			Fail(record.m_RequestId, -32602, "unsupported params schema version");
			return;
		}
		if (m_Commands.Count() >= COMMAND_CAPACITY)
		{
			Fail(record.m_RequestId, -32001, "connector command queue is full");
			return;
		}

		DTC_PendingCommand command = new DTC_PendingCommand();
		command.m_RequestId = record.m_RequestId;
		command.m_Params = record.m_Params;
		command.m_Handler = handler;
		m_Commands.Insert(command);
		ScheduleDrain();
	}

	protected void ScheduleDrain()
	{
		if (m_DrainScheduled || !m_Online || m_Commands.IsEmpty())
			return;
		m_DrainScheduled = true;
		GetGame().GetCallqueue().CallLater(DrainOne, 1, false);
	}

	protected void DrainOne()
	{
		m_DrainScheduled = false;
		if (!m_Online || m_Commands.IsEmpty())
			return;
		DTC_PendingCommand command = m_Commands[0];
		m_Commands.Remove(0);
		// Scheduled first so a handler script error cannot stall later commands.
		ScheduleDrain();

		string resultJson;
		string error;
		m_Executing = command;
		bool succeeded = command.m_Handler.Execute(command.m_Params, resultJson, error);
		m_Executing = null;
		if (!m_Online)
			return;

		string rpc;
		if (!succeeded)
		{
			if (error.IsEmpty())
				error = "connector handler failed";
			Fail(command.m_RequestId, -32000, error);
		}
		else if (!DTC_JsonShape.IsObject(resultJson) || !BuildSuccess(command.m_RequestId, resultJson, rpc))
		{
			Fail(command.m_RequestId, -32603, "connector handler result is not a JSON object");
		}
		else
		{
			Complete(command.m_RequestId, rpc);
		}
	}

	protected void Fail(string requestId, int code, string message)
	{
		string rpc;
		if (!BuildFailure(requestId, code, message, rpc))
		{
			EndSession("could not encode a connector failure");
			return;
		}
		Complete(requestId, rpc);
	}

	protected void Complete(string requestId, string rpc)
	{
		if (RecordJson(m_NextGameSequence, rpc).Length() > m_RecordLimit && !BuildFailure(requestId, -32603, "connector response exceeds the record limit", rpc))
		{
			EndSession("could not encode a connector failure");
			return;
		}
		Remember(requestId, rpc);
		AppendOutbound(rpc);
	}

	protected void AppendOutbound(string rpc)
	{
		if (!m_Online)
			return;
		string json = RecordJson(m_NextGameSequence, rpc);
		if (m_Outbound.Count() >= OUTBOUND_CAPACITY || m_NextGameSequence < 1 || json.Length() > m_RecordLimit)
		{
			EndSession("game record queue, sequence, or record limit is exhausted");
			return;
		}
		DTC_OutboundRecord record = new DTC_OutboundRecord();
		record.m_Sequence = m_NextGameSequence;
		record.m_Json = json;
		m_Outbound.Insert(record);
		if (m_NextGameSequence == MAX_INTEGER)
			m_NextGameSequence = 0;
		else
			m_NextGameSequence++;
	}

	//! Counts records that hold or have reserved a place in the outbound queue.
	protected int QueuedRecords()
	{
		int count = m_Commands.Count() + m_Outbound.Count();
		if (m_Executing)
			count++;
		return count;
	}

	protected bool BuildExchange(out string body, out int lastSent)
	{
		string head = string.Format("{\"protocol_version\":%1,\"connector_id\":\"%2\",\"session_id\":\"%3\",\"session_token\":\"%4\",\"highest_host_sequence_admitted\":%5,\"game_records\":[", PROTOCOL_VERSION, m_ConnectorId, m_SessionId, m_SessionToken, m_HighestHostSequence);
		string tail = string.Format("],\"maximum_host_records\":%1}", m_BatchLimit);
		string records;
		lastSent = m_HighestGameAck;
		int count = Math.Min(m_Outbound.Count(), m_BatchLimit);
		for (int index = 0; index < count; index++)
		{
			string record = m_Outbound[index].m_Json;
			if (index > 0)
				record = "," + record;
			if (head.Length() + records.Length() + record.Length() + tail.Length() > m_BodyLimit)
				break;
			records += record;
			lastSent = m_Outbound[index].m_Sequence;
		}
		body = head + records + tail;
		return body.Length() <= m_BodyLimit;
	}

	protected string RecordJson(int sequence, string rpc)
	{
		return string.Format("{\"protocol_version\":%1,\"session_id\":\"%2\",\"sequence\":%3,\"rpc\":", PROTOCOL_VERSION, m_SessionId, sequence) + rpc + "}";
	}

	protected bool BuildSuccess(string requestId, string resultJson, out string rpc)
	{
		JsonSaveContext context = new JsonSaveContext();
		bool valid = context.WriteValue("jsonrpc", "2.0");
		valid = context.WriteValue("id", requestId) && valid;
		return valid && Splice(context.SaveToString(), "result", resultJson, rpc);
	}

	protected bool BuildMessage(string method, string paramsJson, out string rpc)
	{
		JsonSaveContext context = new JsonSaveContext();
		bool valid = context.WriteValue("jsonrpc", "2.0");
		valid = context.WriteValue("method", method) && valid;
		return valid && Splice(context.SaveToString(), "params", paramsJson, rpc);
	}

	protected bool BuildFailure(string requestId, int code, string message, out string rpc)
	{
		JsonSaveContext context = new JsonSaveContext();
		bool valid = context.WriteValue("jsonrpc", "2.0");
		valid = context.WriteValue("id", requestId) && valid;
		valid = context.StartObject("error") && valid;
		valid = context.WriteValue("code", code) && valid;
		valid = context.WriteValue("message", message) && valid;
		valid = context.EndObject() && valid;
		rpc = context.SaveToString();
		return valid;
	}

	//! Appends a field holding raw JSON to an encoded object.
	protected bool Splice(string head, string field, string json, out string joined)
	{
		head = head.Trim();
		int last = head.Length() - 1;
		if (last < 1 || head.Get(last) != "}")
			return false;
		joined = head.Substring(0, last) + ",\"" + field + "\":" + json + "}";
		return true;
	}

	protected void RemoveAcknowledged(int gameAck)
	{
		m_HighestGameAck = gameAck;
		while (!m_Outbound.IsEmpty() && m_Outbound[0].m_Sequence <= gameAck)
			m_Outbound.Remove(0);
	}

	protected DTC_CachedResponse FindRecent(string requestId)
	{
		foreach (DTC_CachedResponse response : m_Recent)
		{
			if (response.m_RequestId == requestId)
				return response;
		}
		return null;
	}

	protected bool IsPending(string requestId)
	{
		foreach (DTC_PendingCommand command : m_Commands)
		{
			if (command.m_RequestId == requestId)
				return true;
		}
		return false;
	}

	protected void Remember(string requestId, string rpc)
	{
		if (m_Recent.Count() >= RECENT_CAPACITY)
			m_Recent.Remove(0);
		DTC_CachedResponse response = new DTC_CachedResponse();
		response.m_RequestId = requestId;
		response.m_Rpc = rpc;
		m_Recent.Insert(response);
	}

	protected DTC_HostRecord FindRecentHostRecord(int sequence)
	{
		foreach (DTC_HostRecord record : m_RecentHostRecords)
		{
			if (record.m_Sequence == sequence)
				return record;
		}
		return null;
	}

	protected void RememberHostRecord(DTC_HostRecord record)
	{
		if (m_RecentHostRecords.Count() >= m_BatchLimit)
			m_RecentHostRecords.Remove(0);
		m_RecentHostRecords.Insert(record);
	}

	protected void EndSession(string reason)
	{
		if (!m_Online)
			return;
		Print(string.Format("DTC_CONNECTOR session_ended session=%1 reason=%2", m_SessionId, reason), LogLevel.WARNING);
		m_Online = false;
		m_InFlight = false;
		m_DrainScheduled = false;
		m_Callback = null;
		m_RequestKind = 0;
		m_Executing = null;
		m_Commands.Clear();
		m_Outbound.Clear();
		m_Recent.Clear();
		m_RecentHostRecords.Clear();
		GetGame().GetCallqueue().Remove(BeginExchange);
		GetGame().GetCallqueue().Remove(DrainOne);
		m_RegistrationNonce = GenerateToken("r");
		ScheduleRegistrationRetry();
	}

	protected void ScheduleRegistrationRetry()
	{
		if (!m_Running || m_Online || m_InFlight)
			return;
		GetGame().GetCallqueue().Remove(BeginRegistration);
		GetGame().GetCallqueue().CallLater(BeginRegistration, RETRY_INTERVAL_MS, false);
	}

	protected void ScheduleExchangeRetry()
	{
		if (!m_Running || !m_Online || m_InFlight)
			return;
		ScheduleExchange(RETRY_INTERVAL_MS);
	}

	protected void ScheduleExchange(int delay)
	{
		if (!m_Running || !m_Online || m_InFlight)
			return;
		GetGame().GetCallqueue().Remove(BeginExchange);
		GetGame().GetCallqueue().CallLater(BeginExchange, delay, false);
	}

	protected string GenerateToken(string prefix)
	{
		return string.Format("%1%2-%3-%4-%5", prefix, System.GetUnixTime(), System.GetTickCount(), Math.RandomInt(0, 1000000000), Math.RandomInt(0, 1000000000));
	}

	protected bool ParsePort(string value, out int port)
	{
		if (value.IsEmpty() || value.Length() > 5)
			return false;
		for (int index = 0; index < value.Length(); index++)
		{
			if ("0123456789".IndexOf(value.Get(index)) == -1)
				return false;
		}
		port = value.ToInt();
		return port >= 1 && port <= 65535 && port.ToString() == value;
	}
}

modded class SCR_BaseGameMode
{
	protected override void OnGameStart()
	{
		super.OnGameStart();
		string role = "client";
		if (System.IsConsoleApp() && Replication.IsServer())
			role = "server";
		DTC_Connector.Start(role);
	}
}
