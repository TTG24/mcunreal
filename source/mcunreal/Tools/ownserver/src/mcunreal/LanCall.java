package mcunreal;

import java.io.IOException;
import java.net.*;
import java.nio.charset.StandardCharsets;
import java.util.concurrent.*;

/** Calls out into the local network that this world is open, so that it shows in the server list of others: every one and a half seconds one small packet to the group that Minecraft listens to. */
final class LanCall implements AutoCloseable {
	private static final InetSocketAddress GROUP = new InetSocketAddress("224.0.2.60", 4445);
	private final DatagramSocket out; private final ScheduledExecutorService clock = Executors.newSingleThreadScheduledExecutor(r -> { Thread t = new Thread(r, "LAN call"); t.setDaemon(true); return t; });

	LanCall(String name, int port) throws IOException {
		byte[] text = ("[MOTD]" + name + "[/MOTD][AD]" + port + "[/AD]").getBytes(StandardCharsets.UTF_8); this.out = new DatagramSocket(); DatagramPacket packet = new DatagramPacket(text, text.length, GROUP);
		this.clock.scheduleWithFixedDelay(() -> { try { this.out.send(packet); } catch (IOException e) { OwnServer.LOGGER.warn("The world cannot be shown in the local network: {}", e.toString()); this.clock.shutdown(); } }, 0, 1500, TimeUnit.MILLISECONDS);
	}

	@Override public void close() { this.clock.shutdownNow(); this.out.close(); }
}
