# Desarrollo

- Aplicar Ponytail: cambios pequeños y completos, nombres descriptivos, sin abstracciones para usos hipotéticos.
- Conservar validaciones, seguridad, manejo de errores y accesibilidad.
- Reutilizar NESRecomp y recomp-ui sin editar sus checkouts en `.deps/`.
- Usar la ROM del jugador para las poses, animaciones y máscaras originales. El arte de otros autores llega como resource packs en `resource_packs/`, junto al ejecutable, como en Super Mario Bros. Remastered. El ejecutable lo prepara al arrancar, o lo lee ya convertido de `assets/` (`python3 tools/smb3.py assets`, que también crea `dist/smb3-pc-assets.zip`, sin los iconos de Vryell, para quien solo tenga la ROM). Conserva sus créditos y su licencia.
- Los commits, el paquete de fuentes y los paquetes del juego contienen código, configuración y avisos de licencia. Las ROM, los gráficos extraídos, los atlas adicionales, la carpeta `assets/`, el ZIP de arte, el C del juego generado, las partidas y `docs/VALIDATION.md` permanecen en rutas privadas e ignoradas por Git.
- Ejecutar `python3 -m unittest discover -s tests -v` tras modificar las herramientas, y `ctest --test-dir build -C Release --output-on-failure` tras modificar `src/` o `tests/`.
- Con una ROM local, ejecutar `python3 tools/verify.py` tras cambiar configuración, semillas o motor.
- Distinguir siempre cobertura automatizada, pantallas comprobadas y una partida terminada, y anotarlo en `docs/VALIDATION.md`.
- Medir la fluidez en una ventana visible con `CYC_PACING_LOG` (lo que recogen `diagnostics.cmd` y `diagnostics.sh`): los tiempos sin ventana salen más bajos.
