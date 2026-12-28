# LightTerm – skalintegration för fish.
# Lägg den här raden i ~/.config/fish/config.fish:
#   test -n "$LIGHTTERM"; and source /usr/local/share/lightterm/lightterm-integration.fish
#
# Skickar OSC 133 (kommandoprompt, kommando, slut), OSC 7 (katalog) och
# OSC 9;4 (förlopp via "lightterm-progress 42").

if set -q LIGHTTERM; and not set -q __LIGHTTERM_INTEGRATION
    set -g __LIGHTTERM_INTEGRATION 1
    set -g __lt_started 0
    function __lt_osc
        printf '\e]%s\a' $argv[1]
    end
    function __lt_prompt --on-event fish_prompt
        if test $__lt_started -eq 0
            set -g __lt_started 1
        else
            __lt_osc "133;D;$status"
        end
        __lt_osc "133;A"
        __lt_osc "7;file://"(hostname)(pwd)
    end
    function __lt_preexec --on-event fish_preexec
        __lt_osc "133;C"
    end
    function lightterm-progress
        __lt_osc "9;4;$argv[1];"(test (count $argv) -gt 1; and echo $argv[2]; or echo 0)
    end
end
