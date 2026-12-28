#pragma once

#include "CoreMinimal.h"
#include "Fonts/SlateFontInfo.h"
#include "Widgets/SCompoundWidget.h"

class SBox;

DECLARE_DELEGATE_OneParam(FArelaGo, int32);

// The pause: the view stops behind, softened and darker, with a few words over it and nothing else.
// Mouse, keyboard and gamepad do the same in it.
class SArelaPause : public SCompoundWidget {
  public:
    SLATE_BEGIN_ARGS(SArelaPause) : _bPad(false), _Kind(0) {}
    SLATE_ARGUMENT(bool, bPad)               // the gamepad is what flies
    SLATE_ARGUMENT(int32, Kind)              // the bird that flies, an arela::Kind
    SLATE_ARGUMENT(FVector, Where)           // it is: east and north, m, and its course, degrees
    SLATE_EVENT(FArelaGo, OnGo)              // to one of the Arrivals, while this fades
    SLATE_EVENT(FArelaGo, OnBird)            // on as another arela::Kind, while this fades
    SLATE_EVENT(FSimpleDelegate, OnResume)   // the world goes on, while this fades
    SLATE_EVENT(FSimpleDelegate, OnFadedOut) // to take it off the screen
    SLATE_END_ARGS()

    void Construct(const FArguments &Args);
    static FSlateFontInfo Letter(float Size, int32 Spacing); // of the menu

    enum class EPage {
        Main,
        Places,
        Birds,
        Controls,
        Language,
        Leave
    }; // in the order of its words
    EPage GetPage() const { return Page; }
    int32 GetChosen() const { return Chosen; }
    TSharedPtr<class SArelaMap> GetMap() const { return Map; } // of the places
    bool IsClosing() const { return bClosing; }

    virtual bool SupportsKeyboardFocus() const override { return true; }
    virtual void Tick(const FGeometry &Geometry, double Now, float Seconds) override;
    virtual FReply OnKeyDown(const FGeometry &Geometry, const FKeyEvent &Event) override;
    virtual FNavigationReply OnNavigation(const FGeometry &Geometry,
                                          const FNavigationEvent &Event) override;
    virtual FReply OnMouseButtonDown(const FGeometry &Geometry,
                                     const FPointerEvent &Event) override;
    virtual FReply OnMouseMove(const FGeometry &Geometry, const FPointerEvent &Event) override;
    virtual FCursorReply OnCursorQuery(const FGeometry &Geometry,
                                       const FPointerEvent &Event) const override;

  private:
    void Open(EPage Next);
    void Use(bool bNowPad);      // the device touched last
    void Move(int32 X, int32 Y); // to the right and down, one of them 0
    void Accept();
    void Back();
    void Close();
    TSharedRef<SWidget> Words(const TArray<FString> &All,
                              float Size = 40, // the ones to choose from
                              const TArray<FString> &Notes = {}, int32 First = 0);
    // A page and, under it, the way back: the word after the others.
    TSharedRef<SWidget> WithBack(const TSharedRef<SWidget> &Above, int32 Others);
    TSharedRef<SWidget> BackWord(int32 Others);
    TSharedRef<SWidget> Places();
    TSharedRef<SWidget> Controls();

    FArelaGo OnGo, OnBird;
    FSimpleDelegate OnResume, OnFadedOut;
    TSharedPtr<SBox> Middle;
    TSharedPtr<class SArelaMap> Map;
    FVector Where;
    EPage Page = EPage::Main;
    int32 Chosen = 0, Kind = 0;
    int32 Left = 0; // the place that "back" was reached from
    bool bPad = false, bClosing = false;
    float Shown = 0, PageShown = 0; // 0..1
    TArray<float> Glow;             // 0..1, of each word
};
