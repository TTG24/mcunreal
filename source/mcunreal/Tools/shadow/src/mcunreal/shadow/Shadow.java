package mcunreal.shadow;

import com.mojang.blaze3d.pipeline.RenderTarget;
import com.mojang.blaze3d.systems.RenderSystem;
import com.mojang.renderpearl.api.buffers.GpuBuffer;
import java.io.*;
import java.net.*;
import java.nio.*;
import java.nio.channels.FileChannel;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.util.concurrent.ConcurrentLinkedQueue;
import net.minecraft.client.*;
import net.minecraft.client.gui.screens.*;
import net.minecraft.client.input.*;
import net.minecraft.client.multiplayer.*;
import net.minecraft.client.multiplayer.resolver.ServerAddress;
import org.slf4j.*;

/**
 * Mods have a half that runs in Minecraft's own game: their pages, keys and displays. For them the player's own Minecraft runs beside MCUnreal, without a window and without a sound. It draws nothing but what mods draw, into a piece of memory that both programs see,
 * and it hears the mouse and the keys from MCUnreal. Both talk over a line on this computer: a length, a letter, the rest.
 */
public final class Shadow {
	static final Logger LOGGER = LoggerFactory.getLogger("MCUnreal"); static final int PORT = Integer.getInteger("mcunreal.shadow", 0); private static final int HEAD = 64, BIG = 3840 * 2160 * 4;
	static final InetAddress HERE = here(); private static InetAddress here() { try { return InetAddress.getByAddress(new byte[] { 127, 0, 0, 1 }); } catch (UnknownHostException e) { throw new IllegalStateException(e); } } // NeoForge and Forge turn Java to the newer addresses
	private static DataOutputStream out; private static final ConcurrentLinkedQueue<Runnable> todo = new ConcurrentLinkedQueue<>(); private static MappedByteBuffer shared; private static int number, waiting; private static long lastSum; private static boolean shown; private static String page = ""; private static int mods;

	public static boolean on() { return PORT != 0; } static String page() { return page; }
	/** A page of Minecraft itself: MCUnreal has its own for it. */
	public static boolean foreign(Screen s) { return s != null && (!s.getClass().getName().startsWith("net.minecraft.") || visit || takes && s instanceof net.minecraft.client.gui.screens.inventory.AbstractContainerScreen<?>); }
	private static boolean visit, takes; // visit: a page of a mod has been opened, and what it opens itself belongs to it, whoever made it; takes: mods add something to Minecraft's own pages with slots, so these are shown from here

	/** With the first frame, in every loader alike. */
	private static void begin() {
		try {
			Socket k = new Socket(HERE, PORT); k.setTcpNoDelay(true); out = new DataOutputStream(new BufferedOutputStream(k.getOutputStream())); DataInputStream in = new DataInputStream(new BufferedInputStream(k.getInputStream()));
			try (FileChannel f = FileChannel.open(Path.of(System.getProperty("mcunreal.shadow.picture")), StandardOpenOption.READ, StandardOpenOption.WRITE, StandardOpenOption.CREATE)) { shared = f.map(FileChannel.MapMode.READ_WRITE, 0, HEAD + BIG); } shared.order(ByteOrder.LITTLE_ENDIAN);
			Extras.net(); say('A', System.getProperty("mcunreal.shadow.key", "")); Thread t = new Thread(() -> { try { for (;;) { byte[] b = in.readNBytes(in.readInt()); if (b.length == 0) throw new EOFException(); ByteBuffer m = ByteBuffer.wrap(b); if (b[0] == 'D') Line.give(java.util.Arrays.copyOfRange(b, 1, b.length)); else todo.add(() -> hear((char) m.get(), m)); } } catch (IOException e) { Runtime.getRuntime().halt(0); } }, "MCUnreal line"); t.setDaemon(true); t.start(); // without MCUnreal there is nothing to do here
		} catch (IOException e) { LOGGER.error("MCUnreal cannot be reached", e); Runtime.getRuntime().halt(1); }
	}
	static synchronized void say(char what, byte... rest) { try { out.writeInt(rest.length + 1); out.writeByte(what); out.write(rest); out.flush(); } catch (IOException e) { Runtime.getRuntime().halt(0); } }
	static void say(char what, String text) { say(what, text.getBytes(StandardCharsets.UTF_8)); }

	private static void hear(char what, ByteBuffer m) {
		Minecraft c = Minecraft.getInstance(); long w = c.getWindow().handle(); if ("SJL".indexOf(what) >= 0) LOGGER.info("MCUnreal says {}", what);
		switch (what) {
			case 'S' -> { int width = m.getInt(), height = m.getInt(), scale = m.getInt(); c.options.guiScale().set(scale); c.getWindow().setWindowed(width, height); c.resizeGui(); }
			case 'J' -> { if (c.level != null) c.disconnectFromWorld(net.minecraft.network.chat.Component.empty()); String at; try { at = "127.0.0.1:" + Line.open(m); } catch (IOException e) { LOGGER.error("No line for packets", e); return; } ConnectScreen.startConnecting(new TitleScreen(), c, ServerAddress.parseString(at), new ServerData("MCUnreal", at, ServerData.Type.OTHER), false, null); }
			case 'T' -> { place = new double[] { m.getDouble(), m.getDouble(), m.getDouble() }; turn = new float[] { m.getFloat(), m.getFloat() }; flags = m.getInt(); int slot = m.getInt(); if (c.player != null && slot >= 0 && slot < 9 && c.player.getInventory().getSelectedSlot() != slot) c.player.getInventory().setSelectedSlot(slot); }
			case 'L' -> { Line.close(); place = null; if (c.level != null) c.disconnectFromWorld(net.minecraft.network.chat.Component.empty()); }
			case 'M' -> c.mouseHandler.onMove(w, m.getDouble(), m.getDouble(), m.getDouble(), m.getDouble());
			case 'B' -> c.mouseHandler.onButton(w, new MouseButtonInfo(m.getInt(), m.getInt()), m.getInt());
			case 'W' -> c.mouseHandler.onScroll(w, m.getDouble(), m.getDouble());
			case 'K' -> { int key = m.getInt(), code = m.getInt(), with = m.getInt(), how = m.getInt(); c.keyboardHandler.keyPress(w, how, new KeyEvent(key, code, with, how == com.mojang.blaze3d.platform.InputConstants.REPEAT)); }
			case 'C' -> c.keyboardHandler.charTyped(w, new CharacterEvent(m.getInt()));
			case 'E' -> { if (c.player != null && c.gui.screen() == null) c.gui.setScreen(new net.minecraft.client.gui.screens.inventory.InventoryScreen(c.player)); }
			case 'Y' -> { Screen list = modList(); if (list != null) { visit = true; c.gui.setScreen(list); } }
			case 'I' -> { if (c.player != null && c.level != null) { byte[] b = new byte[m.remaining()]; m.get(b); var in = new net.minecraft.network.RegistryFriendlyByteBuf(io.netty.buffer.Unpooled.wrappedBuffer(b), c.level.registryAccess()); for (var slot : c.player.inventoryMenu.slots) slot.set(net.minecraft.world.item.ItemStack.OPTIONAL_STREAM_CODEC.decode(in)); told = null; } }
			case 'R' -> { byte[] b = new byte[m.remaining()]; m.get(b); String[] two = new String(b, StandardCharsets.UTF_8).split("\t"); if (two.length == 2) Extras.key(c, two[0], two[1]); }
			case 'Q' -> { if (c.gui.screen() != null) c.gui.setScreen(null); }
			default -> LOGGER.warn("MCUnreal said {}", what);
		}
	}

	private static int look; private static byte[] told;
	/** What lies in the player's inventory: moved here, so MCUnreal has to hear it. All 46 places, as they go over the network. */
	private static void inventory(Minecraft c) {
		if (c.player == null || c.level == null) return; var b = new net.minecraft.network.RegistryFriendlyByteBuf(io.netty.buffer.Unpooled.buffer(), c.level.registryAccess()); for (var slot : c.player.inventoryMenu.slots) net.minecraft.world.item.ItemStack.OPTIONAL_STREAM_CODEC.encode(b, slot.getItem()); byte[] now = new byte[b.readableBytes()]; b.readBytes(now); if (java.util.Arrays.equals(now, told)) return; told = now; say('I', now);
	}
	private static final String[] MOD_LISTS = { "com.terraformersmc.modmenu.api.ModMenuApi", "net.neoforged.neoforge.client.gui.modlist.ModListScreen", "net.neoforged.neoforge.client.gui.ModListScreen", "net.minecraftforge.client.gui.ModListScreen" };
	private static boolean has(String... any) { for (String n : any) try { Class.forName(n, false, Shadow.class.getClassLoader()); return true; } catch (ClassNotFoundException | LinkageError e) { } return false; }
	/** The page where the settings of all mods are: Mod Menu for Fabric, their own one for NeoForge and Forge. */
	private static Screen modList() {
		for (String n : MOD_LISTS) try { Class<?> k = Class.forName(n); if (n.contains(".modlist.")) return (Screen) k.getMethod("create", Screen.class).invoke(null, (Object) null); return n.endsWith("Api") ? (Screen) k.getMethod("createModsScreen", Screen.class).invoke(null, (Object) null) : (Screen) k.getConstructor(Screen.class).newInstance((Object) null); } catch (ClassNotFoundException e) { } catch (ReflectiveOperationException | LinkageError e) { LOGGER.warn("The list of mods cannot be opened", e); } return null;
	}
	/** NeoForge and Forge tell their mods about everything that happens on a page: does one of them listen? */
	private static boolean heard(String events) {
		boolean neo = events.startsWith("net.neoforged."); for (String kind : new String[] { "Init$Pre", "Init$Post", "Render$Pre", "Render$Background", "Render$Foreground", "Render$Post", "BackgroundRendered", "MouseButtonPressed$Pre", "MouseButtonPressed$Post", "MouseButtonReleased$Pre", "MouseButtonReleased$Post", "MouseDragged$Pre", "MouseDragged$Post", "MouseScrolled$Pre", "MouseScrolled$Post", "KeyPressed$Pre", "KeyPressed$Post", "KeyReleased$Pre", "KeyReleased$Post", "CharacterTyped$Pre", "CharacterTyped$Post", "RenderInventoryMobEffects" }) try {
			Class<?> event = Class.forName(events + kind); Object of = null; if (neo) { Object bus = Class.forName("net.neoforged.neoforge.common.NeoForge").getField("EVENT_BUS").get(null); var list = bus.getClass().getDeclaredMethod("getListenerList", Class.class); list.setAccessible(true); Object all = list.invoke(bus, event); for (Object l : (Object[]) all.getClass().getMethod("getListeners").invoke(all)) if (!l.toString().contains("net.neoforged.")) of = l; }
			else { Object bus = event.getField("BUS").get(null); if ((boolean) Class.forName("net.minecraftforge.eventbus.api.bus.EventBus").getMethod("hasListeners").invoke(bus)) of = "somebody"; }
			if (of != null) { LOGGER.info("{} listens to {}", of, kind); return true; }
		} catch (ClassNotFoundException | NoSuchFieldException e) { } catch (ReflectiveOperationException | LinkageError | RuntimeException e) { if (asked++ < 3) LOGGER.warn("Nobody knows who listens to {}: {}", kind, e.toString()); } return false;
	}
	/** Does a mod listen to this event of Fabric? */
	static boolean listened(String events, String name) {
		try { Object e = Class.forName(events).getField(name).get(null); Class<?> k = e.getClass(); while (k != null) try { var f = k.getDeclaredField("handlers"); f.setAccessible(true); for (Object h : (Object[]) f.get(e)) if (h != null && !h.getClass().getName().startsWith("net.fabricmc.")) return true; return false; } catch (NoSuchFieldException x) { k = k.getSuperclass(); } LOGGER.warn("Nobody knows who listens to {}", name); }
		catch (ClassNotFoundException e) { } catch (ReflectiveOperationException | RuntimeException | LinkageError e) { if (asked++ < 3) LOGGER.warn("Nobody knows who listens to {}: {}", name, e.toString()); } return false;
	}
	/** Does a mod listen to this event of NeoForge? */
	static boolean hears(String event) { try { Class<?> e = Class.forName(event); Object bus = Class.forName("net.neoforged.neoforge.common.NeoForge").getField("EVENT_BUS").get(null); var list = bus.getClass().getDeclaredMethod("getListenerList", Class.class); list.setAccessible(true); Object all = list.invoke(bus, e); for (Object l : (Object[]) all.getClass().getMethod("getListeners").invoke(all)) if (!l.toString().contains("net.neoforged.")) return true; } catch (ReflectiveOperationException | LinkageError | RuntimeException e) { } return false; }
	private static int asked;
	/** Does any mod reach into the pages with slots? It listens to them, or it has changed their classes. */
	private static boolean hooks() {
		if (heard("net.minecraftforge.client.event.ScreenEvent$") || heard("net.minecraftforge.client.event.ContainerScreenEvent$") || heard("net.neoforged.neoforge.client.event.ScreenEvent$")) return true;
		for (String n : new String[] { "BEFORE_INIT", "AFTER_INIT" }) if (listened("net.fabricmc.fabric.api.client.screen.v1.ScreenEvents", n)) return true;
		for (String n : new String[] { "AbstractContainerScreen", "InventoryScreen", "CreativeModeInventoryScreen", "AbstractRecipeBookScreen", "EffectsInInventory" }) try { if (mixed(Class.forName("net.minecraft.client.gui.screens.inventory." + n)) != null) return true; } catch (ClassNotFoundException | LinkageError e) { } return false;
	}
	/** Which mod has put its own code into a class of Minecraft's? Every such method says whose it is. */
	static String mixed(Class<?> k) {
		try { for (var m : k.getDeclaredMethods()) for (var a : m.getAnnotations()) if (a.annotationType().getName().endsWith(".MixinMerged")) { String of = (String) a.annotationType().getMethod("mixin").invoke(a); if (!of.startsWith("net.fabricmc.") && !of.startsWith("mcunreal.") && !of.startsWith("net.neoforged.") && !of.startsWith("net.minecraftforge.")) { LOGGER.info("{} has changed {}", of, k.getSimpleName()); return of; } } }
		catch (ReflectiveOperationException | LinkageError | RuntimeException e) { LOGGER.warn("Nobody knows who has changed {}: {}", k.getName(), e.toString()); } return null;
	}
	private static double[] place; private static float[] turn; private static int flags; // where the player is in MCUnreal: they walk there and not here
	public static void put(net.minecraft.client.player.LocalPlayer p) { if (place == null || p == null) return; p.setPos(place[0], place[1], place[2]); p.setDeltaMovement(0, 0, 0); p.setYRot(turn[0]); p.setXRot(turn[1]); p.setYHeadRot(turn[0]); p.setOnGround((flags & 1) != 0); p.setShiftKeyDown((flags & 2) != 0); p.setSprinting((flags & 4) != 0); }

	/** At the start of every frame, on Minecraft's own thread. */
	public static void frame() { if (out == null) begin(); try { work(); } catch (Throwable t) { if (wrong++ < 9) LOGGER.error("Something of MCUnreal went wrong", t); } } private static int wrong; // the mods go on in any case
	private static void work() {
		for (Runnable r; (r = todo.poll()) != null; ) try { r.run(); } catch (Throwable t) { LOGGER.error("What MCUnreal wanted did not work", t); }
		Minecraft c = Minecraft.getInstance(); if (mods == 0 && c.isGameLoadFinished() && c.gui.overlay() == null) { mods = 1; look = 0; say('G', c.gui.screen() != null && has(MOD_LISTS) ? "1" : "0"); Models.blocks(c); Extras.keys(c); }
		if (mods == 1 && c.level != null && c.player != null) Models.items(c);
		if (place != null && (flags & 8) == 0 && c.level != null && c.player != null && c.player.isAlive() && c.gui.screen() != null && !foreign(c.gui.screen()) && !(c.gui.screen() instanceof LevelLoadingScreen)) c.gui.setScreen(null); // MCUnreal has closed its page
		if (mods == 1 && !takes && look-- <= 0) { look = 60; if (takes = hooks()) { LOGGER.info("Mods add something to the pages with slots"); say('P', "1"); } } // some join in only when a world is there
		if (c.gui.screen() == null) visit = false; else if (foreign(c.gui.screen()) && !(c.gui.screen() instanceof net.minecraft.client.gui.screens.inventory.AbstractContainerScreen<?>)) visit = true; if (!page.isEmpty()) inventory(c);
		if (place != null) Shapes.step(c, c.player == null ? net.minecraft.world.phys.Vec3.ZERO : new net.minecraft.world.phys.Vec3(place[0], place[1] + c.player.getEyeHeight(), place[2]), (flags & 16) != 0);
		String now = foreign(c.gui.screen()) ? c.gui.screen().getClass().getName() : ""; if (!now.equals(page)) { page = now; say('O', now); }
	}
	static java.util.Set<String> own(Options o) { var s = new java.util.HashSet<String>(); for (var f : Options.class.getFields()) try { if (f.get(o) instanceof KeyMapping k) s.add(k.getName()); else if (f.get(o) instanceof KeyMapping[] all && !f.getName().equals("keyMappings")) for (KeyMapping k : all) s.add(k.getName()); } catch (ReflectiveOperationException e) { } return s; }

	private static final GpuBuffer[] ring = new GpuBuffer[3]; private static int room, next, turnOf, idle;
	/** The finished frame: brought back from the graphics card, and handed over when it is another one than before. */
	public static void picture(RenderTarget from) {
		if (shared == null || mods == 0 || waiting > 1 || from.getColorTexture() == null || (!shown && page.isEmpty() && ++idle % 3 != 0)) return; int w = from.width, h = from.height, size = w * h * 4; if (size > BIG) return; // two on the way are enough; where nothing is shown a look now and then will do
		if (room != size) { for (GpuBuffer old : ring) if (old != null) old.close(); for (int i = 0; i < ring.length; i++) ring[i] = RenderSystem.getDevice().createBuffer(() -> "MCUnreal picture", GpuBuffer.USAGE_MAP_READ | GpuBuffer.USAGE_COPY_DST, size); room = size; waiting = 0; turnOf++; }
		waiting++; int mine = turnOf; GpuBuffer b = ring[next++ % ring.length]; RenderSystem.getDevice().createCommandEncoder().copyTextureToBuffer(from.getColorTexture(), b, 0, 0);
		RenderSystem.queueFencedTask(() -> {
			if (mine != turnOf) return; waiting--; try (var seen = b.map(true, false)) {
				ByteBuffer px = seen.data().order(ByteOrder.LITTLE_ENDIAN); LongBuffer l = px.asLongBuffer(); long sum = w * 31L + h, any = 0; int first = -1, last = -1, row = w / 2; for (int y = 0; y < h; y++) { long r = 0, s = 0; for (int x = 0, i = y * row; x < row; x++, i++) { long v = l.get(i); r |= v; s = s * 31 + v; } if (r != 0) { any |= r; if (first < 0) first = y; last = y; } sum = sum * 1000003 + s; }
				boolean something = any != 0; if (sum == lastSum || !something && !shown) return; lastSum = sum; shown = something; int half = number & 1; number++; // rows from first to last hold something; the picture lies in one of two halves, so that nobody reads what is being written
				int top = Math.max(first, 0), rows = something ? last - top + 1 : 0; long at = HEAD + (long) half * (BIG / 2); if (size > BIG / 2) at = HEAD; for (int y = 0; y < rows; y++) shared.put((int) at + y * w * 4, px, (last - y) * w * 4, w * 4); top = rows > 0 ? h - 1 - last : 0; // the card keeps the lowest row first
				ByteBuffer m = ByteBuffer.allocate(24).putInt(w).putInt(h).putInt((int) at).putInt(top).putInt(rows).putInt(number); say('F', m.array());
			} catch (Throwable t) { LOGGER.error("The picture cannot be read", t); }
		});
	}
}
