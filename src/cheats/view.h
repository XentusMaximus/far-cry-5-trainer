#pragma once

namespace entities {

// The field of view of the world, and of the hands with the weapon, in degrees. shift moves the hands
// in meters to the right, forward and up, less so the more the player aims.
// closer: in first person also what is less than 10 cm from the eye is drawn, such as the back of a gun.
// third shows the player's whole body, and puts the camera behind it, this far back, to the right and up.
struct View {
    bool fov = false;
    float degrees = 90;
    bool hands = false;
    float handsDegrees = 60;
    float shift[3] = {};
    bool third = false;
    float back = 2.5f, right = 0.5f, up = 0.2f;
    bool closer = false;
};
struct GameView { float degrees, handsDegrees; };
void SetView(const View& view);
GameView GamesView();  // what the game would use, or zeros when it is not known yet
bool ViewWorks();
bool ThirdWorks();

// How far the player looks through the sights of the weapon, from 0 (from the hip) to 1. It is 0 in third person,
// where no sights are on the screen. Only known while it is watched.
void WatchSights(bool wanted);
float Sights();
bool SightsWork();

}  // namespace entities
