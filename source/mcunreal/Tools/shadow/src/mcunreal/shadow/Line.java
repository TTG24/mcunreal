package mcunreal.shadow;

import java.io.*;
import java.net.*;
import java.nio.*;
import java.nio.charset.StandardCharsets;
import java.util.concurrent.LinkedBlockingQueue;

/**
 * A server on this computer that has nothing of its own: Minecraft joins it, and gets every packet that MCUnreal gets from the real one, byte for byte. What mods send comes back the same way, and MCUnreal decides what goes on.
 * Only the beginning is played here: who is it, come in. MCUnreal has signed in at the real server already.
 */
final class Line {
	private static final int LONGEST = 1 << 23, DONE = 2, READY = 3; private static Line now;
	private final ServerSocket door = new ServerSocket(0, 1, Shadow.HERE); private final LinkedBlockingQueue<byte[]> down = new LinkedBlockingQueue<>(); private final byte[] id; private final String name; private volatile Socket k;

	private Line(byte[] id, String name) throws IOException { this.id = id; this.name = name; Thread t = new Thread(this::run, "MCUnreal packets"); t.setDaemon(true); t.start(); }
	/** Who: 16 bytes for the player's number, then the name. Returns the port to join. */
	static synchronized int open(ByteBuffer who) throws IOException { close(); byte[] id = new byte[16]; who.get(id); byte[] n = new byte[who.remaining()]; who.get(n); now = new Line(id, new String(n, StandardCharsets.UTF_8)); return now.door.getLocalPort(); }
	static synchronized void close() { if (now == null) return; try { now.door.close(); if (now.k != null) now.k.close(); } catch (IOException e) { } now.down.add(new byte[0]); now = null; }
	static synchronized void give(byte[] packet) { if (now != null && packet.length > 0) now.down.add(packet); }

	private static int number(InputStream in) throws IOException { int v = 0; for (int i = 0; i < 5; i++) { int b = in.read(); if (b < 0) throw new EOFException(); v |= (b & 127) << 7 * i; if (b < 128) return v; } throw new IOException("a number is too long"); }
	private static void number(OutputStream out, int v) throws IOException { while ((v & ~127) != 0) { out.write(v & 127 | 128); v >>>= 7; } out.write(v); }
	private static byte[] packet(InputStream in) throws IOException { int n = number(in); if (n <= 0 || n > LONGEST) throw new IOException("a packet of " + n + " bytes"); byte[] b = in.readNBytes(n); if (b.length < n) throw new EOFException(); return b; }
	private static void send(OutputStream out, byte[] b) throws IOException { number(out, b.length); out.write(b); }

	private void run() {
		try (Socket s = this.door.accept()) {
			this.k = s; s.setTcpNoDelay(true); InputStream in = new BufferedInputStream(s.getInputStream(), 65536); OutputStream out = new BufferedOutputStream(s.getOutputStream(), 1 << 18); packet(in); packet(in); // where to, and who
			ByteArrayOutputStream b = new ByteArrayOutputStream(); byte[] n = this.name.getBytes(StandardCharsets.UTF_8); number(b, DONE); b.write(this.id); number(b, n.length); b.write(n); number(b, 0); b.write(this.id); b.write(0); send(out, b.toByteArray()); out.flush();
			byte[] first; do first = packet(in); while (first[0] != READY);
			Thread t = new Thread(() -> { try { for (;;) { byte[] p = this.down.take(); if (p.length == 0) return; send(out, p); if (this.down.isEmpty()) out.flush(); } } catch (IOException | InterruptedException e) { } }, "MCUnreal packets in"); t.setDaemon(true); t.start(); for (;;) Shadow.say('U', packet(in));
		} catch (IOException e) { if (!this.door.isClosed()) Shadow.LOGGER.info("The line of packets has ended: {}", e.toString()); }
	}
}
