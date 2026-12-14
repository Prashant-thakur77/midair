import { loadFont as inter } from "@remotion/google-fonts/Inter";
import { loadFont as grotesk } from "@remotion/google-fonts/SpaceGrotesk";
import { loadFont as sora } from "@remotion/google-fonts/Sora";
import { loadFont as manrope } from "@remotion/google-fonts/Manrope";
import { loadFont as mono } from "@remotion/google-fonts/JetBrainsMono";
import { film } from "./film";

const loaders = { Inter: inter, SpaceGrotesk: grotesk, Sora: sora, Manrope: manrope } as const;
// fontsOffline: skip Google Fonts (no network at render time) and use locally installed families
const offline = (film.theme as { fontsOffline?: boolean }).fontsOffline;
const display = offline ? { fontFamily: `${film.theme.display}, Inter, system-ui, sans-serif` }
  : (loaders[film.theme.display ?? "Inter"] as typeof inter)("normal", { weights: ["400", "500", "600", "700"], subsets: ["latin"] });
const code = offline ? { fontFamily: "JetBrains Mono, DejaVu Sans Mono, monospace" }
  : mono("normal", { weights: ["400", "600"], subsets: ["latin"] });

export const T = {
  ...film.theme,
  font: display.fontFamily,
  monoFont: code.fontFamily,
  // type scale at 1080p (readable after YouTube compression on a laptop)
  h1: 112, h2: 76, h3: 52, body: 40, small: 30, label: 26,
  safeX: 96, safeY: 84,
};
