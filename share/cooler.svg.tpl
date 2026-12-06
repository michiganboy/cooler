<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 64 64" width="64" height="64">
  <rect width="64" height="64" rx="14" fill="{{ icon_body }}"/>
  <circle cx="32" cy="32" r="24" fill="none" stroke="{{ icon_main }}" stroke-width="2"/>
  <g fill="{{ icon_main }}">
    <path id="blade" d="M29 28C19 24 22 12 33 13c8 1 7 7 1 12l-3 3z"/>
    <use href="#blade" transform="rotate(120 32 32)"/>
    <use href="#blade" transform="rotate(240 32 32)"/>
    <circle cx="32" cy="32" r="4"/>
  </g>
</svg>
