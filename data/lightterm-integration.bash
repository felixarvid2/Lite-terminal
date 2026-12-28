# LightTerm – skalintegration för bash.
# Lägg den här raden i ~/.bashrc:
#   [ -n "$LIGHTTERM" ] && . /usr/local/share/lightterm/lightterm-integration.bash
#
# Skriptet skickar OSC 133 (varje kommandoprompt, kommando och slut), OSC 7
# (aktuell katalog) och OSC 9;4 (förlopp via "lightterm-progress").
# Då fungerar hopp mellan kommandoprompt (Alt+Page Up/Down),
# "Kopiera kommandots utdata" (Ctrl+Skift+O) och rätt katalog för nya flikar.

if [ -n "$LIGHTTERM" ] && [ -z "${__LIGHTTERM_INTEGRATION:-}" ]; then
    __LIGHTTERM_INTEGRATION=1
    __lt_prompt=1
    __lt_osc() { printf '\033]%s\007' "$1"; }
    __lt_precmd() {
        local st=$?
        if [ -z "${__lt_started:-}" ]; then
            __lt_started=1
            __lt_osc "133;A"
        else
            __lt_osc "133;D;$st"
            __lt_osc "133;A"
        fi
        __lt_osc "7;file://${HOSTNAME:-localhost}${PWD}"
        __lt_prompt=1
    }
    __lt_preexec() {
        if [ -n "$__lt_prompt" ]; then
            __lt_prompt=
            __lt_osc "133;C"
        fi
    }
    case "$PROMPT_COMMAND" in
        *__lt_precmd*) ;;
        "") PROMPT_COMMAND="__lt_precmd" ;;
        *) PROMPT_COMMAND="__lt_precmd;$PROMPT_COMMAND" ;;
    esac
    trap '__lt_preexec' DEBUG
    # Visa förlopp i flikens titel: lightterm-progress 42 (0 stänger av)
    lightterm-progress() { __lt_osc "9;4;$1;${2:-0}"; }
fi
