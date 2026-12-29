# LightTerm – skalintegration för nushell.
# Lägg den här raden i ~/.config/nushell/config.nu:
#   if ($env.LIGHTTERM? != null) { source "/usr/local/share/lightterm/lightterm-integration.nu" }
#
# Skickar OSC 133 (kommandoprompt, kommando, slut med status), OSC 7 (katalog)
# och OSC 9;4 (förlopp via "lightterm-progress 42").

if ($env.LIGHTTERM? != null) and (($env.__LIGHTTERM_INTEGRATION? | default "") == "") {
    $env.__LIGHTTERM_INTEGRATION = "1"
    $env.__lt_started = false

    def __lt_osc [s: string] {
        print -n $"(char esc)]($s)(char bel)"
    }

    def --env lightterm-progress [state: int, pct?: int] {
        __lt_osc $"9;4;($state);($pct | default 0)"
    }

    $env.config = ($env.config | upsert hooks.pre_prompt (
        $env.config.hooks.pre_prompt | append {
            if $env.__lt_started {
                __lt_osc $"133;D;($env.LAST_EXIT_CODE | default 0)"
            } else {
                $env.__lt_started = true
            }
            __lt_osc "133;A"
            __lt_osc $"7;file://(hostname)(pwd)"
        }
    ))
    $env.config = ($env.config | upsert hooks.pre_execution (
        $env.config.hooks.pre_execution | append {
            __lt_osc "133;C"
        }
    ))
}
