#pragma once

#include <SFML/Audio/Music.hpp>

class Jeu
{
private:
    sf::Music musiqueFond;
    bool musiqueDemarree = false;

public:
    Jeu();
    void lancer();
};