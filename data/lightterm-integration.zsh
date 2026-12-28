# LightTerm – skalintegration för zsh.
# Lägg den här raden i ~/.zshrc:
#   [[ -n "$LIGHTTERM" ]] && source /usr/local/share/lightterm/lightterm-integration.zsh
#
# Skickar OSC 133 (kommandoprompt, kommando, slut), OSC 7 (katalog) och
# OSC 9;4 (förlopp via "lightterm-progress 42").

if [[ -n "$LIGHTTERM" && -z "${__LIGHTTERM_INTEGRATION:-}" ]]; then
    __LIGHTTERM_INTEGRATION=1
    typeset -g __lt_prompt=0 __lt_started=0
    __lt_osc() { print -rn -- $'\e]'"$1"$'\a'; }
    __lt_precmd() {
        local st=$?
        if (( ! __lt_started )); then
            __lt_started=1
            __lt_osc "133;A"
        else
            __lt_osc "133;D;$st"
            __lt_osc "133;A"
        fi
        __lt_osc "7;file://${HOST}${PWD}"
        __lt_prompt=1
        return $st
    }
    __lt_preexec() {
        if (( __lt_prompt )); then
            __lt_prompt=0
            __lt_osc "133;C"
        fi
    }
    typeset -ga precmd_functions preexec_functions
    precmd_functions+=(__lt_precmd)
    preexec_functions+=(__lt_preexec)
    lightterm-progress() { __lt_osc "9;4;$1;${2:-0}"; }
fi
