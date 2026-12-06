#pragma once
// Tips (iPhone / iPad app only, 2 Dec 2026): Apple in-app purchases, "consumable", they unlock nothing. The products are made in
// App Store Connect with the ids below; until they exist Apple returns none and the page shows no heart. An AUv3 cannot buy,
// so only the standalone app asks. Page events: 'tipInfo' -> 'tipProducts' {list:[{id,price}]}, 'tipBuy' {id} -> 'tipDone' {ok}.
#if JUCE_IN_APP_PURCHASES
#include <juce_product_unlocking/juce_product_unlocking.h>

struct TipJar : private juce::InAppPurchases::Listener
{
    std::function<void (const juce::Identifier&, juce::var)> emit;

    TipJar()           { juce::InAppPurchases::getInstance()->addListener (this); }
    ~TipJar() override { juce::InAppPurchases::getInstance()->removeListener (this); }

    static juce::StringArray ids()   { return { "com.dubchords.dubchords106.tip1", "com.dubchords.dubchords106.tip5",
                                                "com.dubchords.dubchords106.tip10", "com.dubchords.dubchords106.tip20", "com.dubchords.dubchords106.tip100" }; }
    void ask()                       { if (juce::JUCEApplicationBase::isStandaloneApp()) juce::InAppPurchases::getInstance()->getProductsInformation (ids()); }
    void buy (const juce::String& id) { if (ids().contains (id)) juce::InAppPurchases::getInstance()->purchaseProduct (id); }

private:
    void productsInfoReturned (const juce::Array<juce::InAppPurchases::Product>& ps) override
    {
        juce::Array<juce::var> list;
        for (auto& id : ids())      // in our order (small to big); only the ones Apple knows, with Apple's price text
            for (auto& p : ps)
                if (p.identifier == id && p.price.isNotEmpty())
                { auto* o = new juce::DynamicObject(); o->setProperty ("id", p.identifier); o->setProperty ("price", p.price); list.add (juce::var (o)); }
        auto* o = new juce::DynamicObject(); o->setProperty ("list", list);
        if (emit) emit ("tipProducts", juce::var (o));
    }
    void productPurchaseFinished (const juce::InAppPurchases::Listener::PurchaseInfo&, bool ok, const juce::String&) override
    {
        auto* o = new juce::DynamicObject(); o->setProperty ("ok", ok);
        if (emit) emit ("tipDone", juce::var (o));
    }
};
#endif
