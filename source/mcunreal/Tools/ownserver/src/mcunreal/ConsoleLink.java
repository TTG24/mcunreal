package mcunreal;

import com.mojang.logging.LogUtils;
import java.io.*;
import java.net.*;
import java.nio.charset.StandardCharsets;
import java.util.*;
import java.util.concurrent.CopyOnWriteArrayList;
import org.slf4j.Logger;

/**
 * The console of the own server on 127.0.0.1 in the format of Java's remote console (net.minecraft.server.rcon.thread.RconClient), so the client's MCLocalConsole and
 * dev/rcon.py work as before. After the word "@link" a connection also gets every change of the server's state at once, as answers with the request id 0 (Net/MCOwnServer.cpp).
 */
final class ConsoleLink {
	private static final Logger LOGGER = LogUtils.getLogger();
	private final ServerSocket socket;
	private final String password;
	private final List<Client> links = new CopyOnWriteArrayList<>();
	private volatile OwnServer server;
	private volatile String last = "";

	ConsoleLink(int port, String password) throws IOException {
		if (password.isEmpty()) throw new IOException("rcon.password is empty");
		this.password = password; this.socket = new ServerSocket(port, 10, InetAddress.getByName("127.0.0.1"));
	}

	void ready(OwnServer server) {
		this.server = server;
		Thread t = new Thread(() -> { while (!this.socket.isClosed()) try { Client c = new Client(this.socket.accept()); c.setDaemon(true); c.start(); } catch (IOException e) { if (!this.socket.isClosed()) LOGGER.info("IO exception: ", e); } }, "Console listener");
		t.setDaemon(true); t.start();
	}

	void push(String line) {
		if (line.startsWith("@state")) { synchronized (this) { if (line.equals(this.last)) return; this.last = line; } }
		for (Client c : this.links) c.send(0, 0, line);
	}

	void close() { try { this.socket.close(); } catch (IOException ignored) { } for (Client c : this.links) c.shut(); }

	private final class Client extends Thread {
		private final Socket client;
		private boolean authed;

		Client(Socket client) throws IOException { super("Console client"); this.client = client; client.setTcpNoDelay(true); }

		@Override
		public void run() {
			try (DataInputStream in = new DataInputStream(new BufferedInputStream(this.client.getInputStream()))) {
				while (true) {
					int size = Integer.reverseBytes(in.readInt()); if (size < 10 || size > 65536) return;
					int id = Integer.reverseBytes(in.readInt()), type = Integer.reverseBytes(in.readInt()); byte[] body = in.readNBytes(size - 8); if (body.length != size - 8) return;
					String text = new String(body, 0, body.length - 2, StandardCharsets.UTF_8);
					if (type == 3) { this.authed = text.equals(ConsoleLink.this.password); this.send(this.authed ? id : -1, 2, ""); }
					else if (type != 2) this.send(id, 0, "Unknown request " + Integer.toHexString(type));
					else if (!this.authed) this.send(-1, 2, "");
					else if (text.equals("@link")) { ConsoleLink.this.links.add(this); this.send(id, 0, ConsoleLink.this.server.state()); }
					else this.answer(id, ConsoleLink.this.server.command(text));
				}
			} catch (IOException ignored) { // it has gone
			} finally { ConsoleLink.this.links.remove(this); this.shut(); }
		}

		private void answer(int id, String text) { do { int n = Math.min(1300, text.length()); this.send(id, 0, text.substring(0, n)); text = text.substring(n); } while (!text.isEmpty()); } // at most 4096 bytes a packet, as Java

		synchronized void send(int id, int type, String text) {
			byte[] b = text.getBytes(StandardCharsets.UTF_8); ByteArrayOutputStream bytes = new ByteArrayOutputStream(b.length + 14); DataOutputStream o = new DataOutputStream(bytes);
			try { o.writeInt(Integer.reverseBytes(b.length + 10)); o.writeInt(Integer.reverseBytes(id)); o.writeInt(Integer.reverseBytes(type)); o.write(b); o.writeShort(0); this.client.getOutputStream().write(bytes.toByteArray()); }
			catch (IOException e) { this.shut(); }
		}

		void shut() { try { this.client.close(); } catch (IOException ignored) { } }
	}
}
