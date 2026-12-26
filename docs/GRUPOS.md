# Grupos del menú HOME: las reglas

[English](GROUPS.md)

Un grupo es **una forma de mirar HOME**: enseña solo lo que tú pones en él. No mueve, copia ni borra nada.
"Todo" es HOME entero, como siempre.

> Grupo y carpeta no son lo mismo. En una **carpeta** el juego se guarda: sale de HOME y está en un solo sitio.
> En un **grupo** el juego se etiqueta: sigue en HOME y puede estar en varios a la vez.

## Qué puede tener un grupo

| Regla | |
| --- | --- |
| Contenido | Juegos y apps, carpetas enteras, widgets y pines. |
| Cuántos | Hasta 8 grupos. Un juego puede estar en todos los que quieras. |
| Nombre | Hasta 24 letras. Si se repite (o si es "Todo"), al segundo se le añade un número: "Acción 2". |
| "Todo" | Siempre existe, va primero y no se puede cambiar ni borrar. |
| Sin grupos | Si no has creado ninguno, HOME no cambia: ni nombre abajo, ni filas nuevas en las opciones. |
| De quién son | De la consola, no de cada usuario. |

## Cambiar de grupo

| Regla | |
| --- | --- |
| Con mando | **R** pasa al siguiente. Después del último vuelve a "Todo". |
| Tocando | El nombre del grupo, abajo. |
| R mantenido | Sigue abriendo el aspecto del juego. R + A sigue siendo de Atmosphère. |
| Grupos vacíos | R se los salta. |
| El selector | Se queda en el mismo juego si también está en el grupo nuevo; si no, en su carpeta; si no, en el primero. |
| Cuándo no cambia | Con una carpeta abierta, un juego en la mano, moviendo páginas o con una ventana encima. |

## Vistas, orden y tamaño

| Regla | |
| --- | --- |
| Vistas | Los grupos son los mismos en cuadrícula, una fila y estantería. |
| Mi orden | Cada grupo tiene el suyo, el mismo en las tres vistas. Lo nuevo va al final. |
| A-Z y recientes | Es un ajuste general: vale para "Todo" y para los grupos. |
| Mover | Lo que mueves ocupa el lugar de aquello donde lo sueltas y el resto se recoloca, sin huecos. Si estabas en A-Z o recientes, pasa a "Mi orden". |
| Páginas | Un grupo no tiene páginas propias: no se añaden, mueven, rellenan ni borran. |
| Tamaño, carátula y cartucho | Son del juego: si los cambias en un grupo, cambian en todas partes. |

## Carpetas

| Regla | |
| --- | --- |
| Un juego que está en una carpeta | En el grupo se ve suelto. En "Todo" sigue dentro de su carpeta. |
| La carpeta entera | Se puede añadir y se abre igual. |
| Meter o sacar juegos de una carpeta | Arrastrando, solo desde "Todo". En un grupo, soltar un juego sobre una carpeta solo cambia el orden. |

## Ocultar

| Regla | |
| --- | --- |
| Quitarlo de una vista | Solo afecta a "Todo". En sus grupos se sigue viendo. |
| Widgets | En una fila solo salen los que esa vista puede mostrar. |
| Widgets de "reciente" y "al azar" | Miran toda la consola, no solo el grupo. |

## Lo que se crea y lo que se borra

| Regla | |
| --- | --- |
| Crear una carpeta, un widget o un pin dentro de un grupo | Entra en ese grupo, y también aparece en "Todo". |
| Instalar un juego | Aparece en "Todo". No entra solo en ningún grupo. |
| Desinstalar un juego | Deja de verse. Si lo reinstalas, vuelve a sus grupos. |
| Borrar una carpeta o un widget | Sale de todos los grupos. |
| Borrar un grupo | Sus juegos siguen en HOME. |
| El grupo que ves se queda vacío o lo borras | Vuelves a "Todo". |

## Al volver

| Regla | |
| --- | --- |
| De un juego | Al mismo grupo. |
| Al encender la consola | A "Todo". |

## Para quien toque el código

- El código está en [WiiUMenuAppGroups.cpp](../projects/menu/src/core/WiiUMenuAppGroups.cpp). Se guarda en `config/SwitchU/settings.json`, en `groups`: nombre e identificadores, en su orden.
- `buildRootFolderModel()` es el único sitio que decide qué se ve. Mientras hay un grupo en pantalla, **`m_model` no es el orden de HOME**: nada debe escribir `m_layoutSlots` a partir de él.
- Lo que se borra para siempre llama a `leaveGroups()`. Lo que se crea desde HOME llama a `joinShownGroup()`.
- Los números de carpetas y widgets se reutilizan: `pruneGroups()` quita al arrancar los que ya no existen, para que uno nuevo no aparezca en un grupo donde nadie lo puso.
- Si un cambio llega con una ventana encima, `m_groupsDirty` lo anota y `settleGroups()` lo enseña al cerrarla.
- El grupo en pantalla forma parte de la huella de la imagen de salida (`leaveLayoutFingerprint`): si cambia, la imagen guardada no se usa.
