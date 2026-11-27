// Integration-test transport. Each instance represents one player's loopback link.
using System;
using System.Net;
using System.Net.Sockets;
using System.Threading;

public sealed class UdpLossRelay : IDisposable
{
    readonly UdpClient local = new UdpClient(new IPEndPoint(IPAddress.Loopback, 0));
    readonly UdpClient upstream = new UdpClient(new IPEndPoint(IPAddress.Loopback, 0));
    readonly Thread worker;
    IPEndPoint player;
    volatile bool stopping;
    int frames;
    byte[] held;
    public int Port { get { return ((IPEndPoint)local.Client.LocalEndPoint).Port; } }
    public int Dropped, Reordered, Repairs;
    public Exception Error;

    public UdpLossRelay(int serverPort)
    {
        upstream.Connect(IPAddress.Loopback, serverPort);
        worker = new Thread(Run) { IsBackground = true };
        worker.Start();
    }

    void Run()
    {
        try {
            while (!stopping) {
                while (local.Available > 0) {
                    IPEndPoint source = null;
                    byte[] data = local.Receive(ref source);
                    if (player == null) player = source;
                    if (player.Equals(source)) upstream.Send(data, data.Length);
                }
                while (upstream.Available > 0) {
                    IPEndPoint source = null;
                    byte[] data = upstream.Receive(ref source);
                    if (data[0] == 1 && Dropped == 0) { Dropped++; continue; }
                    if (data[0] == 17) Repairs++;
                    if ((data[0] & 7) == 5) {
                        frames++;
                        // A four-frame gap exceeds the two-frame piggyback history.
                        if (frames >= 15 && frames <= 18) { Dropped++; continue; }
                        if (frames == 8) { held = data; continue; }
                    }
                    local.Send(data, data.Length, player);
                    if (held != null && frames >= 9) {
                        local.Send(held, held.Length, player);
                        held = null;
                        Reordered++;
                    }
                }
                Thread.Sleep(1);
            }
        } catch (Exception e) { Error = e; }
    }

    public void Dispose()
    {
        stopping = true;
        worker.Join();
        local.Close();
        upstream.Close();
    }
}
