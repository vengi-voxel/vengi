import { DiscordSDK } from "@discord/embedded-app-sdk";

const loader = document.getElementById("loader");
const status = document.getElementById("status");
const canvas = document.getElementById("canvas");

function fail(error) {
	loader.hidden = false;
	document.getElementById("track").hidden = true;
	status.textContent = "Could not start " + document.title + ". " + error;
}

async function start() {
	const clientId = location.hostname.match(/^([0-9]+)\.discordsays\.com$/)?.[1];
	if (!clientId) throw new Error("Open this activity in Discord.");
	status.textContent = "Connecting to Discord...";
	const sdk = new DiscordSDK(clientId, {disableConsoleLogOverride: true});
	const timeout = setTimeout(() => fail("Discord did not respond."), 15000);
	try {
		await sdk.ready();
	} finally {
		clearTimeout(timeout);
	}

	// Each activity instance has its own room, independent of browser room codes.
	const bytes = new TextEncoder().encode(sdk.clientId + ":" + sdk.instanceId);
	const digest = new Uint8Array(await crypto.subtle.digest("SHA-256", bytes));
	const room = Array.from(digest, byte => byte.toString(16).padStart(2, "0")).join("");
	const prefix = "/.proxy";
	const file = "/" + document.body.dataset.scene + ".vengi";
	status.textContent = "Loading " + document.title + "...";
	const response = await fetch(prefix + file);
	const scene = new Uint8Array(await readScene(response));
	status.textContent = "Loading player...";

	canvas.addEventListener("contextmenu", event => event.preventDefault());
	window.Module = {
		canvas,
		arguments: [
			"--scene", file, "--scene-source", location.origin + file,
			"--connect", prefix + "/network/activities/" + room,
			"-set", "highscore_url", location.origin + prefix + "/api/highscore",
		],
		locateFile: name => prefix + "/" + name,
		preRun: [() => window.Module.FS.writeFile(file, scene)],
		postRun: [() => {
			loader.hidden = true;
			canvas.focus();
		}],
		onAbort: fail,
	};
	const script = document.createElement("script");
	script.src = prefix + "/vengi-scenegame.js";
	script.onerror = () => fail("Player download failed.");
	document.body.append(script);
}

start().catch(fail);
