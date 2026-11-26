import { createRequire } from "node:module";
import { homedir } from "node:os";
import { join } from "node:path";
import { pathToFileURL } from "node:url";
import { mkdir, readFile, writeFile } from "node:fs/promises";

const bundled = join(homedir(), ".cache", "codex-runtimes", "codex-primary-runtime", "dependencies", "node");
const resolveRuntime = createRequire(join(process.env.LIGRAPLUS_ARTIFACT_RUNTIME || bundled, "resolver.cjs"));
const toolPath = pathToFileURL(resolveRuntime.resolve("@oai/artifact-tool")).href;
const { Presentation, PresentationFile, column, row, text, rule, fill, hug, fixed } = await import(toolPath);

const p = Presentation.create({ slideSize: { width: 1280, height: 720 } });
const colors = { paper: "#F7F5EE", ink: "#132F39", teal: "#00716F", muted: "#435B60", line: "#B9C8BE",
  warm: "#A33E1C", white: "#FFFFFF", cover: "#10353A", light: "#B9E4D4" };

const line = (value, size, options = {}) => text(value, {
  name: options.name || value.slice(0, 38), width: options.width || fill, height: hug,
  style: { typeface: options.mono ? "Consolas" : "Arial", fontSize: size, color: options.color || colors.ink,
    bold: options.bold || false },
});
const stack = (children, gap = 15, width = fill) => column({ width, height: hug, gap }, children);
const across = (children, gap = 30) => row({ width: fill, height: hug, gap }, children);
const divider = (color = colors.line) => rule({ width: fill, stroke: color, weight: 2 });
const label = (s) => line(s, 19, { color: colors.teal, bold: true, mono: true });
const body = (s) => line(s, 27, { color: colors.muted });
const strong = (s) => line(s, 30, { bold: true });
const code = (s, size = 30) => line(s, size, { mono: true, bold: true, color: colors.teal });

function slide(n, section, title, content, notes) {
  const s = p.slides.add();
  s.background.fill = colors.paper;
  s.compose(stack([
    line(`PROJECT 13  /  ${section}`, 17, { color: colors.teal, bold: true, mono: true }),
    line(title, 47, { name: "slide-title", bold: true }),
    divider(),
    stack(content, 21),
    line(`LIGRA+ COURSE PROJECT                                          ${String(n).padStart(2, "0")} / 09`,
      15, { color: colors.muted, mono: true }),
  ], 28), { frame: { left: 72, top: 54, width: 1136, height: 610 }, baseUnit: 4 });
  s.speakerNotes.textFrame.setText(notes);
}

{
  const s = p.slides.add();
  s.background.fill = colors.cover;
  s.compose(stack([
    line("PROJECT 13   /   COMPRESSED GRAPH TRAVERSAL", 19, { color: colors.light, bold: true, mono: true }),
    line("Traverse the graph.", 72, { color: colors.white, bold: true }),
    line("Store fewer bytes.", 72, { color: colors.light, bold: true }),
    divider(colors.light),
    line("A C++17 and OpenMP study inspired by Ligra+", 31, { color: colors.white }),
    line("Project 13 team · Kshitij Gupta", 24, { color: colors.light }),
    line("Shun, Dhulipala & Blelloch · DCC 2015", 20, { color: colors.light, mono: true }),
  ], 22), { frame: { left: 79, top: 88, width: 1110, height: 560 }, baseUnit: 4 });
  s.speakerNotes.textFrame.setText("0:00–0:25. We implemented and measured a directed BFS kernel inspired by Ligra+. The experiment asks how much storage compression saves, how it affects traversal time, and when chunking helps.");
}

slide(2, "MOTIVATION", "What does it cost to read an edge?", [
  strong("CSR stores a fixed-width neighbor ID for every edge."),
  body("Nearby sorted neighbor IDs often differ by a small number. A variable-byte gap can use one byte where a CSR neighbor uses four."),
  strong("Our experiment measures the trade-off."),
  body("Compact adjacency lists reduce stored bytes. Decoding and scheduling add work to the traversal that reads them."),
], "0:25–0:55. Compare graph bytes, latency and preprocessing cost independently. The benchmark uses the same graph and BFS source for both representations.");

slide(3, "UPSTREAM", "Ligra expands a frontier with edgeMap", [
  code("vertexSubset  →  edgeMap  →  next vertexSubset"),
  body("Upstream Ligra supports sparse and dense traversal and can process both compressed and uncompressed graph storage."),
  strong("The course kernel uses sparse outgoing traversal."),
  body("It retains frontier expansion and atomic discovery, with explicit shortest-path distances in C++17 and OpenMP."),
], "0:55–1:25. Show where the ideas came from. Upstream uses a parent array for BFS and has a more general framework. This project independently implements outgoing CSR, a codec, and a shared BFS kernel. Source: Shun and Blelloch, PPoPP 2013, and Shun et al., DCC 2015.");

slide(4, "REPRESENTATION", "CSR ranks become variable-byte gaps", [
  across([
    stack([label("EXAMPLE · SOURCE RANK 20"), code("Neighbors   7, 10, 145"), code("Gaps      −13,  3, 135")], 18, fixed(570)),
    stack([label("BYTES IN HEX"), code("19  03  87 01", 42), body("First gap → ZigZag 25")], 18, fixed(505)),
  ], 48),
  body("The high bit signals continuation. The archive stores a contiguous byte payload, per-vertex offsets and degrees, and the original ID table."),
], "1:25–2:00. Signed first gaps are relative to source ranks, so lower-numbered neighbors are natural. Ranks follow sorted original IDs. Point out that the ZigZag of negative 13 is 25 and 135 requires two bytes.");

slide(5, "D1 · CORRECTNESS", "Every decoded adjacency list must match", [
  code("Directed input  →  normalized CSR  →  archive", 29),
  body("Remove duplicate arcs and self-loops. Keep direction, every known vertex, and its original ID."),
  strong("Validate by vertex, degree and ordered neighbors."),
  body("Tests cover empty lists, negative first gaps, 64-bit IDs, byte boundaries, corrupt streams and archive offsets."),
], "2:00–2:30. Losslessness is defined against the documented normalized graph. Decoding restores original IDs, including isolated vertices. Malformed archives are validated before parallel traversal.");

slide(6, "D2 · OPENMP BFS", "One thread wins each discovery", [
  code("distance[v].CAS(−1, level + 1)", 35),
  body("Workers scan the current frontier. Each winner batches new vertices in a thread-local buffer before claiming disjoint output slots."),
  strong("A barrier completes the level before the swap."),
  body("CSR and compressed runs use the same discovery kernel. Every distance, including −1, matches a sequential queue-based BFS."),
], "2:30–3:05. Compare-and-swap owns the discovery. A worker flushes a block once, and the barrier prevents the next iteration from reading partially published frontier entries.");

slide(7, "D3 · GRANULARITY", "Each chunk can restart independently", [
  code("Whole list  /  4096  /  1024  /  256  /  128", 32),
  body("Each chunk carries a source-relative first gap and an indexed byte range. A high-degree vertex can give work to multiple threads."),
  strong("More chunks add offsets and scheduling work."),
  body("Tests decode chunks in reverse order and compare exact adjacency and complete BFS distances at every width."),
], "3:05–3:40. Contrast one long serial adjacency stream with independent work on smaller pieces. A separate per-vertex chunk index and more restart gaps add overhead even when many lists fit in one chunk.");

const lines = (await readFile("results/granularity.csv", "utf8")).trim().split(/\r?\n/);
const keys = lines.shift().split(",");
const measured = lines.map(s => Object.fromEntries(s.split(",").map((value, i) => [keys[i], value])));
const whole = measured.filter(r => r.threads === "4" && r.chunk === "0");
const tableRow = (values, header = false) => across(values.map((value, i) =>
  line(value, header ? 18 : 24, {
    width: fixed([335, 170, 180, 215, 125][i]), bold: header || i === 0,
    mono: header || i > 0, color: header ? colors.teal : colors.ink,
  })), 13);

slide(8, "MEASUREMENTS", "Whole lists saved 12–51% of graph storage", [
  line("GitHub Actions · Xeon 6973P-C · 4 OpenMP threads · medians of five trials", 22, { color: colors.muted }),
  tableRow(["GRAPH", "SAVING", "CSR BFS", "COMPRESSED BFS", "UNITS"], true),
  divider(),
  ...whole.map(r => tableRow([r.dataset.replace(".txt", ""), `${Number(r.saving_pct).toFixed(1)}%`,
    Number(r.csr_bfs_ms).toFixed(2), Number(r.compressed_bfs_ms).toFixed(2), "ms"])),
], "3:40–4:30. This is the Linux CI fallback, not Sharanga. Whole-list compression saved the most on the random-local inputs. At four threads all whole-list BFS medians were slower than their paired CSR medians. The saved CSVs include isolated working-set probes and every chunk width.");

slide(9, "TAKEAWAYS", "Storage savings do not guarantee faster BFS", [
  strong("D1–D3 passed exact correctness checks."),
  body("Use the layout that matches the workload. Whole lists minimize metadata. Chunking exposes hub parallelism at an added cost."),
  strong("Sharanga CPU measurements remain pending."),
  body("The account lacked a compute-partition association. The repository includes the Linux results, Slurm scripts, and an offline demo."),
], "4:30–5:00. Recap byte savings, correct distances and the chunk trade-off. Future work is a same-node 4–32 thread sweep with a valid Sharanga CPU association, and finer control over chunk scheduling.");

const qa = "build/presentation-preview";
await mkdir(qa, { recursive: true });
const pptx = await PresentationFile.exportPptx(p);
await pptx.save("presentation/ligraplus.pptx");
for (const [i, s] of p.slides.items.entries()) {
  const blob = await p.export({ slide: s, format: "png", scale: 1 });
  await writeFile(join(qa, `slide-${i + 1}.png`), new Uint8Array(await blob.arrayBuffer()));
}
