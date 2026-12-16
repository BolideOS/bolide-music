#ifndef FAKENETWORK_H
#define FAKENETWORK_H

#include "uploadnetwork.h"

// Stands in for the Wi-Fi bring-up: the test decides when the address comes,
// goes or the start fails, and counts what the session asked for.
class FakeNetwork : public UploadNetwork
{
public:
    int starts = 0;
    int stops = 0;

    void start() override { ++starts; }
    void stop() override { ++stops; }
};

#endif // FAKENETWORK_H
