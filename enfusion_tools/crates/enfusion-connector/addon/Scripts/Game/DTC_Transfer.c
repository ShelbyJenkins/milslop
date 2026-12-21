// Keep the returned transfer and its source alive until the final chunk is acknowledged.
class DTC_Transfer
{
	protected RestContext m_Context;
	protected ref RestCallback m_Callback;
	protected ref array<int> m_Data;
	protected ref FileHandle m_File;
	protected string m_TemporaryFile;
	protected string m_Id;
	protected int m_WordsPerChunk;
	protected int m_Total;
	protected int m_Offset;
	protected int m_ChunkEnd;

	static ref DTC_Transfer SendData(int port, string id, int wordsPerChunk, int totalBytes, notnull array<int> data)
	{
		if (totalBytes < 0 || data.Count() != totalBytes / 4 + (totalBytes % 4 != 0))
			return null;
		DTC_Transfer transfer = Open(port, id, wordsPerChunk, totalBytes);
		if (transfer)
		{
			transfer.m_Data = data;
			transfer.SendNext();
		}
		return transfer;
	}

	static ref DTC_Transfer SendFile(int port, string id, int wordsPerChunk, notnull FileHandle file)
	{
		DTC_Transfer transfer = Open(port, id, wordsPerChunk, file.GetLength());
		if (transfer)
		{
			transfer.m_File = file;
			transfer.SendNext();
		}
		return transfer;
	}

	static ref DTC_Transfer SendTemporaryFile(int port, string id, int wordsPerChunk, string path)
	{
		FileHandle file = FileIO.OpenFile(path, FileMode.READ);
		DTC_Transfer transfer;
		if (file)
			transfer = Open(port, id, wordsPerChunk, file.GetLength());
		if (!transfer)
		{
			if (file)
				file.Close();
			FileIO.DeleteFile(path);
			return null;
		}
		transfer.m_File = file;
		transfer.m_TemporaryFile = path;
		transfer.SendNext();
		return transfer;
	}

	static ref DTC_Transfer ReportFailure(int port, string id, int wordsPerChunk, string reason)
	{
		DTC_Transfer transfer = Open(port, id, wordsPerChunk, 0);
		if (transfer)
			transfer.Fail(reason);
		return transfer;
	}

	protected static ref DTC_Transfer Open(int port, string id, int wordsPerChunk, int totalBytes)
	{
		if (port < 1 || port > 65535 || id.IsEmpty() || wordsPerChunk < 1 || wordsPerChunk > 65536 || totalBytes < 0)
			return null;
		RestApi api = GetGame().GetRestApi();
		if (!api)
			return null;
		DTC_Transfer transfer = new DTC_Transfer();
		transfer.m_Context = api.GetContext(string.Format("http://127.0.0.1:%1/", port));
		if (!transfer.m_Context || !transfer.m_Context.SetHeaders("Content-Type,application/json,Accept,application/json"))
			return null;
		transfer.m_Context.SetTimeout(5);
		transfer.m_Id = id;
		transfer.m_WordsPerChunk = wordsPerChunk;
		transfer.m_Total = totalBytes;
		return transfer;
	}

	protected void SendNext()
	{
		// Math.Min promotes the subtraction to float and loses tail bytes above 16 MiB.
		int bytes = m_Total - m_Offset;
		int maximum = m_WordsPerChunk * 4;
		if (bytes > maximum)
			bytes = maximum;
		int whole = bytes / 4;
		int tail = bytes % 4;
		array<int> words = {};
		if (m_File)
		{
			m_File.Seek(m_Offset);
			if (whole > 0 && m_File.ReadArray(words, 4, whole) != whole * 4)
			{
				Fail("Engine failed to read the transfer source");
				return;
			}
			if (tail > 0)
			{
				int last;
				if (m_File.Read(last, tail) != tail)
				{
					Fail("Engine failed to read the transfer source");
					return;
				}
				words.Insert(last);
			}
		}
		else
		{
			int count = whole + (tail != 0);
			for (int i = 0; i < count; i++)
				words.Insert(m_Data[m_Offset / 4 + i]);
		}
		JsonSaveContext json = new JsonSaveContext();
		if (!json.WriteValue("id", m_Id) || !json.WriteValue("total", m_Total) || !json.WriteValue("offset", m_Offset) || !json.WriteValue("words", words))
		{
			Fail("Engine failed to encode a transfer chunk");
			return;
		}
		m_ChunkEnd = m_Offset + bytes;
		if (m_ChunkEnd == m_Total && !m_TemporaryFile.IsEmpty())
			ReleaseTemporaryFile();
		m_Callback = new RestCallback();
		m_Callback.SetOnSuccess(OnSuccess);
		m_Callback.SetOnError(OnError);
		m_Context.POST(m_Callback, "v1/connectors/transfer", json.SaveToString());
	}

	protected void OnSuccess(RestCallback callback = null)
	{
		if (!callback || callback != m_Callback)
			return;
		JsonLoadContext ack = new JsonLoadContext();
		int received;
		if (!ack.LoadFromString(callback.GetData()) || !ack.ReadValue("received", received) || received != m_ChunkEnd)
		{
			Fail("Engine received an invalid transfer acknowledgement");
			return;
		}
		m_Offset = received;
		if (m_Offset < m_Total)
			SendNext();
		else
			EndTransfer();
	}

	protected void OnError(RestCallback callback = null)
	{
		if (callback == m_Callback)
			Fail("Engine failed to send a transfer chunk");
	}

	protected void Fail(string reason)
	{
		if (!m_TemporaryFile.IsEmpty())
			ReleaseTemporaryFile();
		JsonSaveContext failure = new JsonSaveContext();
		failure.WriteValue("id", m_Id);
		failure.WriteValue("error", reason);
		m_Callback = new RestCallback();
		m_Callback.SetOnSuccess(OnFailureSent);
		m_Callback.SetOnError(OnFailureSent);
		m_Context.POST(m_Callback, "v1/connectors/transfer", failure.SaveToString());
	}

	protected void OnFailureSent(RestCallback callback = null)
	{
		if (callback == m_Callback)
			EndTransfer();
	}

	protected void EndTransfer()
	{
		if (!m_TemporaryFile.IsEmpty())
			ReleaseTemporaryFile();
		m_Callback = null;
		m_Context = null;
		m_File = null;
		m_Data = null;
	}

	protected void ReleaseTemporaryFile()
	{
		m_File.Close();
		m_File = null;
		FileIO.DeleteFile(m_TemporaryFile);
		m_TemporaryFile = string.Empty;
	}
}
