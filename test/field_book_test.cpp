#include "field_book.h"
#include <cassert>
#include <cstdio>
int main(){
    FieldBook book{};
    Detection d{};
    d.type=DetectionType::CAMERA;
    d.mac[3]=d.mac[4]=d.mac[5]=0xdd;
    book.note(d);
    assert(!book.lab.total&&!book.journal.total);
    book.toggle();
    book.note(d);
    d.channel=6;
    d.type=DetectionType::FLOCK;
    book.note(d);book.note(d);
    assert(book.lab.total==3&&book.lab.wifi==2&&book.lab.top==1);
    assert(book.lab.next(0)==1&&book.lab.next(1)==9&&!book.lab.next(9));
    book.toggle();
    book.note(d);
    assert(!book.running&&book.lab.total==3);
    book.toggle();
    assert(!book.lab.total&&!book.lab.last&&!book.lab.top&&!book.lab.next(0));
    d.mac[5]=0;
    book.note(d);
    d.mac[3]=d.mac[4]=0;
    book.note(d);
    d.restored=1;
    book.note(d);
    d.restored=0;
    d.type=DetectionType::COUNT;
    book.note(d);
    d.type=DetectionType::UNKNOWN;
    book.note(d);
    assert(book.journal.total==2&&book.journal.wifi==2&&!book.lab.total);
    book.journal.total=UINT32_MAX;
    d.type=DetectionType::FLOCK;
    book.note(d);
    assert(book.journal.total==UINT32_MAX&&book.journal.byType[1]==2);
    puts("Field Book run, type, radio, isolation and reset checks passed");
}
