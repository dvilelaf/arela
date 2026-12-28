#pragma once

#include "CoreMinimal.h"

// Everything the game writes, in its three languages. The names of the places are not here: they
// are the official ones, in Galician, in every language.
//   X(key, Galician, Spanish, English)
#define ARELA_WORDS(X)                                                                             \
    X(Night, "Noite", "Noche", "Night")                                                            \
    X(Sunrise, "Amencer", "Amanecer", "Sunrise")                                                   \
    X(Morning, "Mañá", "Mañana", "Morning")                                                        \
    X(Midday, "Mediodía", "Mediodía", "Midday")                                                    \
    X(Afternoon, "Tarde", "Tarde", "Afternoon")                                                    \
    X(Sunset, "Solpor", "Atardecer", "Sunset")                                                     \
    X(Dusk, "Anoitecer", "Anochecer", "Dusk")                                                      \
    X(Clearing, "Nubes e claros", "Nubes y claros", "Sun and clouds")                              \
    X(Nordes, "Nordés", "Nordés", "Northeast wind")                                                \
    X(Calm, "Calma", "Calma", "Calm")                                                              \
    X(Fog, "Néboa", "Niebla", "Fog")                                                               \
    X(Storm, "Temporal", "Temporal", "Storm")                                                      \
    X(Resume, "Seguir", "Seguir", "Resume")                                                        \
    X(GoTo, "Ir a…", "Ir a…", "Go to…")                                                            \
    X(Bird, "Ave", "Ave", "Bird")                                                                  \
    X(NorIs, "Mascato. Déixase caer desde o alto e entra no mar coma unha frecha.",                \
      "Alcatraz atlántico. Se deja caer desde lo alto y entra en el mar como una flecha.",         \
      "Northern gannet. It drops from high above and enters the sea like an arrow.")               \
    X(RaiIs, "Falcón peregrino. Nada cae máis rápido polo aire.",                                  \
      "Halcón peregrino. Nada cae más rápido por el aire.",                                        \
      "Peregrine falcon. Nothing falls faster through the air.")                                   \
    X(BrisIs, "Gaivota patiamarela. Xoga co vento e descansa sobre a auga.",                       \
      "Gaviota patiamarilla. Juega con el viento y descansa sobre el agua.",                       \
      "Yellow-legged gull. It plays with the wind and rests on the water.")                        \
    X(Controls, "Controis", "Controles", "Controls")                                               \
    X(Language, "Lingua", "Idioma", "Language")                                                    \
    X(Quit, "Saír", "Salir", "Quit")                                                               \
    X(Stay, "Quedar", "Quedarse", "Stay")                                                          \
    X(QuitGame, "Saír do xogo", "Salir del juego", "Quit the game")                                \
    X(Back, "Volver", "Volver", "Back")                                                            \
    X(Itself, "Galego", "Español", "English")                                                      \
    X(Fly, "Voar", "Volar", "Fly")                                                                 \
    X(Turn, "Virar", "Girar", "Turn")                                                              \
    X(Flap, "Bater as ás", "Batir las alas", "Flap")                                               \
    X(Brake, "Frear", "Frenar", "Slow down")                                                       \
    X(Dive, "Picar", "Caer en picado", "Dive")                                                     \
    X(Acrobatics, "Acrobacia", "Acrobacia", "Acrobatics")                                          \
    X(Land, "Pousar e despegar", "Posarse y despegar", "Land and take off")                        \
    X(LookAround, "Ollar arredor", "Mirar alrededor", "Look around")                               \
    X(Zoom, "Achegar ou afastar a vista", "Acercar o alejar la vista", "Move the view in or out")  \
    X(Gaze, "Contemplar", "Contemplar", "Gaze")                                                    \
    X(Rewind, "Volver atrás", "Volver atrás", "Rewind")                                            \
    X(Hour, "Cambiar a hora", "Cambiar la hora", "Change the hour")                                \
    X(Weather, "Cambiar o tempo", "Cambiar el tiempo", "Change the weather")                       \
    X(Music, "Música", "Música", "Music")                                                          \
    X(PlaceNames, "Nomes do lugar", "Nombres del lugar", "Place names")                            \
    X(Pause, "Pausa", "Pausa", "Pause")                                                            \
    X(Mouse, "Rato", "Ratón", "Mouse")                                                             \
    X(Wheel, "Roda do rato", "Rueda del ratón", "Mouse wheel")                                     \
    X(Click, "Clic", "Clic", "Click")                                                              \
    X(RightClick, "Clic dereito, mantido", "Clic derecho, mantenido", "Right click, held")         \
    X(Space, "Espazo", "Espacio", "Space")                                                         \
    X(Shift, "Maiús", "Mayús", "Shift")                                                            \
    X(LeftStick, "Panca esquerda", "Palanca izquierda", "Left stick")                              \
    X(RightStick, "Panca dereita", "Palanca derecha", "Right stick")                               \
    X(PressStick, "Premer a panca dereita", "Pulsar la palanca derecha", "Press the right stick")  \
    X(PadUpDown, "Cruceta arriba ou abaixo", "Cruceta arriba o abajo", "D-pad up or down")         \
    X(PadSides, "Cruceta esquerda ou dereita", "Cruceta izquierda o derecha", "D-pad left or right")

enum class EWord {
#define X(Key, ...) Key,
    ARELA_WORDS(X)
#undef X
        Count
};

enum class ELanguage { Galician, Spanish, English, Count };

// The first time it is that of the system, or English; the one chosen in the pause is remembered.
namespace ArelaText {

const FString &In(ELanguage Language, EWord Word);
const FString &Say(EWord Word); // in the language of the game

ELanguage GetLanguage();
void SetLanguage(ELanguage Next);
ELanguage Closest(const FString &Locale); // "es_ES", "gl", "pt-BR"...

} // namespace ArelaText
