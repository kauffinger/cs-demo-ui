// Where the site's pages link to.
export const RELEASES = "https://github.com/kauffinger/cs-demo-ui/releases/latest";
export const GITHUB = "https://github.com/kauffinger/cs-demo-ui";
/** The latest release's zip, by the name every release gives it (tools/package_release.ps1). */
export const ZIP = "cs-demo-ui-windows-x64.zip";
// Shared by the guide and FAQ. Show the explanation before offering the ZIP.
export const DOWNLOAD = "/#cope";
export const RELEASE_API = "https://api.github.com/repos/kauffinger/cs-demo-ui/releases/latest";

export const PLAY = "/play/";
function game<T extends string>(mode: T, title: string, slug: string, description: string) {
  return { mode, title, slug, description, href: PLAY + slug + "/" };
}

export const GAMES = {
  defuse: game("defuse", "Defuse", "defuse", "Defuse the bomb with a run of accurate first-shot kills. In your browser, with a keyboard and mouse."),
  rush: game("rush", "Score Rush", "score-rush", "Chain accurate first-shot kills for points. In your browser, with a keyboard and mouse."),
} as const;
