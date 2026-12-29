package mcunreal;

import com.mojang.logging.LogUtils;
import java.io.IOException;
import java.net.*;
import java.nio.charset.StandardCharsets;
import java.util.concurrent.atomic.AtomicInteger;
import net.minecraft.DefaultUncaughtExceptionHandler;
import org.slf4j.Logger;

/** net.minecraft.client.server.LanServerPinger, which only the client jar has. */
final class LanServerPinger extends Thread {
	private static final AtomicInteger UNIQUE_THREAD_ID = new AtomicInteger(0);
	private static final Logger LOGGER = LogUtils.getLogger();
	private final String motd, serverAddress;
	private final DatagramSocket socket;
	private volatile boolean isRunning = true;

	LanServerPinger(String motd, String serverAddress) throws IOException {
		super("LanServerPinger #" + UNIQUE_THREAD_ID.incrementAndGet());
		this.motd = motd; this.serverAddress = serverAddress; this.setDaemon(true); this.setUncaughtExceptionHandler(new DefaultUncaughtExceptionHandler(LOGGER)); this.socket = new DatagramSocket();
	}

	@Override
	public void run() {
		byte[] ping = ("[MOTD]" + this.motd + "[/MOTD][AD]" + this.serverAddress + "[/AD]").getBytes(StandardCharsets.UTF_8);
		while (!this.isInterrupted() && this.isRunning) {
			try { this.socket.send(new DatagramPacket(ping, ping.length, InetAddress.getByName("224.0.2.60"), 4445)); }
			catch (IOException e) { LOGGER.warn("LanServerPinger failed to run", e); break; }
			try { sleep(1500L); } catch (InterruptedException ignored) { }
		}
		this.socket.close();
	}

	@Override
	public void interrupt() { super.interrupt(); this.isRunning = false; }
}
