_virtual_gamepad()
{
    local current
    current="${COMP_WORDS[COMP_CWORD]}"
    COMPREPLY=($(compgen -W \
        "-h --help -V --version --network-only --always-on-top --no-always-on-top" \
        -- "$current"))
}
complete -F _virtual_gamepad virtual-gamepad
