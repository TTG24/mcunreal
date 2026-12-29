package mcunreal;

import java.io.*;
import java.nio.charset.StandardCharsets;
import java.util.*;
import java.util.concurrent.TimeUnit;

/**
 * The Minecraft Launcher starts this in place of the game, after the player pressed Play on "MCUnreal" there. It hands name, id and access token to
 * the MCUnreal launcher through that program's standard input and ends. Also where its Java lies: MCUnreal uses the same one for the player's own worlds. Nothing is written to a file, a log or a command line.
 */
public final class Bridge {
	public static void main(String[] args) {
		System.exit(run(args));
	}

	private static int run(String[] args) {
		Map<String, String> a = new HashMap<>();
		for (int i = 0; i + 1 < args.length; i++) if (args[i].startsWith("--") && !args[i + 1].startsWith("--")) a.put(args[i].substring(2), args[++i]);
		String name = a.get("username"), id = a.get("uuid"), token = a.get("accessToken"), exe = System.getProperty("mcunreal.launcher", "");
		if (name == null || id == null || token == null) return say("The Minecraft Launcher did not hand over a sign-in. Sign in there first, then press Play on MCUnreal.");
		if (exe.isEmpty() || !new File(exe).isFile()) return say("The MCUnreal launcher was not found:\n" + exe + "\n\nWas its folder moved? Open the MCUnreal launcher and press Sign in once; that puts it right.");
		List<String> cmd = new ArrayList<>(List.of(exe, "--from-minecraft"));
		String more = System.getProperty("mcunreal.args", ""); // only the tests set this
		if (!more.isEmpty()) cmd.addAll(List.of(more.split("\\|")));
		try {
			Process p = new ProcessBuilder(cmd).redirectOutput(ProcessBuilder.Redirect.DISCARD).redirectError(ProcessBuilder.Redirect.DISCARD).start();
			try (Writer w = new OutputStreamWriter(p.getOutputStream(), StandardCharsets.UTF_8)) {
				w.write("{\"name\":" + quoted(name) + ",\"id\":" + quoted(id) + ",\"token\":" + quoted(token) + ",\"java\":" + quoted(System.getProperty("java.home", "")) + "}");
			}
			if (!p.waitFor(60, TimeUnit.SECONDS)) return say("The MCUnreal launcher does not answer. Open it yourself and press Sign in again.");
			return switch (p.exitValue()) {
				case 0 -> 0;
				case 4 -> say("MCUnreal is being played right now. Close the game first.");
				default -> say("The MCUnreal launcher could not take the sign-in. Open it yourself and press Sign in again.");
			};
		} catch (IOException e) {
			return say("The MCUnreal launcher could not be started:\n" + exe);
		} catch (InterruptedException e) {
			return 1;
		}
	}

	private static String quoted(String s) {
		StringBuilder b = new StringBuilder("\"");
		for (char c : s.toCharArray()) if (c < 32 || c == '"' || c == '\\') b.append(String.format("\\u%04x", (int) c)); else b.append(c);
		return b.append('"').toString();
	}

	private static int say(String text) {
		System.err.println("MCUnreal: " + text);
		try {
			if (!java.awt.GraphicsEnvironment.isHeadless()) javax.swing.JOptionPane.showMessageDialog(null, text, "MCUnreal", javax.swing.JOptionPane.WARNING_MESSAGE);
		} catch (Throwable t) { /* the text above is in the Minecraft Launcher's log */ }
		return 1;
	}
}
